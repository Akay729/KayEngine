// SPDX-License-Identifier: MIT
// The ambient occlusion computed every frame from the depth and the normals of the G-buffer
// (render::AmbientOcclusionPass): how much of the light that arrives from everywhere reaches each point, from 1
// (nothing in the way) to 0. Full-screen triangles:
//
// - psMain, the pass "AmbientOcclusion": GTAO (Jimenez, Wu, Pesce and Jarabo, "Practical Real-Time Strategies
//   for Accurate Indirect Occlusion", 2016). Around each pixel it looks at a few slices: planes that contain
//   the direction toward the camera and a direction on the screen. On both sides of each slice it finds the
//   horizon, the highest direction that the surfaces within the radius hide, and integrates in closed form the
//   light that arrives between the two horizons, weighted by its cosine with the normal.
// - psFilter, the pass "AmbientOcclusionFilter": removes the noise of the few slices, without mixing surfaces
//   at different depths, at the resolution of psMain's image.
//
// At half resolution two more: psDepth, the pass "AmbientOcclusionDepth", first copies the depth and the
// normal of the surface of each block of 2 x 2 pixels (blockSurface) into images as small as psMain's. The
// points psMain looks at are then as close in memory as at full resolution: reading the G-buffer's depth
// instead, each pixel cost twice as much on the minimum GPU (measured on 16 December 2026). Last,
// psUpsample, the pass "AmbientOcclusionUpsample", brings the filtered image to the full resolution,
// following the edges.
//
// It sees what the screen shows: a surface outside the image, or hidden behind another, occludes nothing.

import common.bindless;
import common.frame;
import common.gbuffer;
import common.math;

// Scalar layout, 48 bytes: frame at 0, depth at 8, normal at 12, source at 16, scale at 20, sliceCount at 24,
// stepCount at 28, radius at 32, intensity at 36, normalSamples at 40, halfDepth at 44. Mirrored by
// AmbientOcclusionPushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    FrameConstants* frame; // the constants of the frame that drew the G-buffer: camera and image size
    uint depth;         // Device::textureIndex of the G-buffer's depth
    // psMain: of normals as large as its image, the G-buffer's or at half resolution psDepth's; psDepth: of
    // the G-buffer's.
    uint normal;
    uint source;        // psFilter and psUpsample: the image of the pass before
    uint scale;         // pixels of the G-buffer for each pixel of psMain's image, on each side: 1 or 2
    uint sliceCount;    // psMain: slices for each pixel
    uint stepCount;     // psMain: points looked at on each side of a slice
    float radius;       // psMain: meters; what is farther occludes nothing
    float intensity;    // psFilter at full resolution and psUpsample: exponent of the result
    uint normalSamples; // of `normal`: with MSAA psMain and psDepth read sample 0, as the depth has
    uint halfDepth;     // at half resolution, psMain, psFilter and psUpsample: psDepth's image
};

[[vk::push_constant]]
PushConstants pushConstants;

// Fraction of the radius within which a surface occludes fully: beyond it, its effect fades out to the radius,
// so that a surface coming into range does not make the image jump.
static const float kFalloffStart = 0.4;
// The slices change direction from pixel to pixel with a pattern of 3 x 3 pixels: the window of the filter, as
// large, always holds all of its directions, wherever it is, and cancels it.
static const uint kPatternSize = 3;
// The filter leaves out the points farther than this from the plane of the surface, as a fraction of their
// distance from the camera.
static const float kDepthTolerance = 0.02;

// Draw 3 vertices with no vertex buffer and culling disabled: one triangle that covers the viewport (the same
// as shaders/tonemap.slang).
[shader("vertex")]
float4 vsMain(uint vertexId : SV_VertexID) : SV_Position
{
    let corner = float2(float((vertexId << 1) & 2), float(vertexId & 2));
    return float4(corner * 2.0 - 1.0, 0.0, 1.0);
}

// The depth as large as psMain's image, which psMain and psFilter read: the G-buffer's, or at half resolution
// psDepth's image.
uint imageDepth()
{
    return pushConstants.scale == 1 ? pushConstants.depth : pushConstants.halfDepth;
}

float loadDepth(int2 texel)
{
    return gTextures[imageDepth()].Load(int3(texel, 0)).r;
}

// Two pixels of a block of 2 x 2 face the same way when their normals are within about 35 degrees.
static const float kSameDirection = 0.82;

// Two pixels side by side, or across a corner, on the same surface: depths within the tolerance of the filter,
// and normals that face the same way.
bool sameSurface(float depthA, float3 normalA, float depthB, float3 normalB)
{
    return abs(depthA - depthB) <= max(depthA, depthB) * kDepthTolerance && dot(normalA, normalB) >= kSameDirection;
}

// At half resolution, the surface that stands for the block of 2 x 2 pixels of the G-buffer at `pixel`, twice
// psMain's pixel: the one that covers most of its pixels, and of two that cover as many the one that faces the
// camera more. A groove or the side of a step one pixel wide, such as the gap between two doors, covers at most
// two pixels of a block, beside the surface it is cut into, which covers the other two and faces the camera:
// it never stands for one, wherever it falls. Otherwise it would where it crosses the top-left pixel and not
// elsewhere, and its occlusion, which the upsampling spreads, would draw a row of dark dots along it. Returns
// the depth of that surface at the top-left pixel, the one psMain computes for, and in `encodedNormal` its
// normal as the G-buffer holds it (octahedralEncode).
float blockSurface(uint2 pixel, out float2 encodedNormal)
{
    // The four pixels: top left, top right, bottom left, bottom right. Gathers give them in the order (0, 1),
    // (1, 1), (1, 0), (0, 0); past the edge of the image, they repeat its last pixels.
    let frame = pushConstants.frame;
    let size = float2(frame->sceneSize);
    let nearest = gSamplers[kSamplerNearestClamp];
    let uv = (float2(pixel) + 1.0) / float2(frame->textureSize);
    let gathered = gTextures[pushConstants.depth].Gather(nearest, uv);
    let depths = float4(gathered.w, gathered.z, gathered.x, gathered.y);
    float2 encoded[4];
    if (pushConstants.normalSamples > 1)
    {
        for (uint i = 0; i < 4; ++i)
        {
            let inside = min(pixel + uint2(i & 1, i >> 1), frame->sceneSize - 1);
            encoded[i] = loadSample(pushConstants.normal, int2(inside), 0, true).xy;
        }
    }
    else
    {
        let x = gTextures[pushConstants.normal].GatherRed(nearest, uv);
        let y = gTextures[pushConstants.normal].GatherGreen(nearest, uv);
        encoded = { float2(x.w, y.w), float2(x.z, y.z), float2(x.x, y.x), float2(x.y, y.y) };
    }
    // The direction toward the camera from the middle of the block, in world space: at depth 0, the far plane
    // at infinity, the inverse of the projection gives the direction of the ray, with z = -1.
    let ndc = (float2(pixel) + 1.0) / size * float2(2.0, -2.0) + float2(-1.0, 1.0);
    let ray = float3(mul(frame->viewFromClip, float4(ndc, 0.0, 1.0)).xy, -1.0);
    let toCamera = mul((float3x3)frame->worldFromView, -normalize(ray));
    float3 normals[4];
    float4 facing;
    for (uint i = 0; i < 4; ++i)
    {
        normals[i] = octahedralDecode(encoded[i]);
        facing[i] = dot(normals[i], toCamera);
    }
    // Which pixels are on the same surface, and how many of the other three are on the surface of each.
    let tops = sameSurface(depths[0], normals[0], depths[1], normals[1]);
    let lefts = sameSurface(depths[0], normals[0], depths[2], normals[2]);
    let fromTopLeft = sameSurface(depths[0], normals[0], depths[3], normals[3]);
    let fromTopRight = sameSurface(depths[1], normals[1], depths[2], normals[2]);
    let rights = sameSurface(depths[1], normals[1], depths[3], normals[3]);
    let bottoms = sameSurface(depths[2], normals[2], depths[3], normals[3]);
    let counts = uint4(uint(tops) + uint(lefts) + uint(fromTopLeft), uint(tops) + uint(fromTopRight) + uint(rights),
                       uint(lefts) + uint(fromTopRight) + uint(bottoms),
                       uint(fromTopLeft) + uint(rights) + uint(bottoms));
    var chosen = 0u;
    for (uint i = 1; i < 4; ++i)
    {
        if (counts[i] > counts[chosen] || (counts[i] == counts[chosen] && facing[i] > facing[chosen]))
        {
            chosen = i;
        }
    }
    // The top-left pixel on that surface is itself.
    if (chosen == 0 || (chosen == 1 && tops) || (chosen == 2 && lefts) || (chosen == 3 && fromTopLeft))
    {
        encodedNormal = encoded[0];
        return depths[0];
    }
    // The other three on one surface: their plane gives its depth at the top-left pixel.
    if (fromTopRight && rights && bottoms)
    {
        encodedNormal = encoded[chosen];
        return depths[1] + depths[2] - depths[3];
    }
    // Otherwise the pixel of that surface nearest to the top-left one stands for it, a pixel off.
    var standing = chosen;
    if (chosen == 3)
    {
        standing = rights ? 1 : (bottoms ? 2 : 3);
    }
    encodedNormal = encoded[standing];
    return depths[standing];
}

// The size of the image the pass draws, and of its depth: the G-buffer's, or half of it rounded up.
float2 imageSize()
{
    return float2((pushConstants.frame->sceneSize + pushConstants.scale - 1) / pushConstants.scale);
}

// The size of the textures that hold such an image (FrameConstants::textureSize).
float2 imageTextureSize()
{
    return float2((pushConstants.frame->textureSize + pushConstants.scale - 1) / pushConstants.scale);
}

// A corner between four texels of an image of `size` texels, for a gather: itself, unless a texel of the four is
// outside the image but inside its texture, where it is undefined. Then it is the nearest corner that is all
// inside. Past the edge of the texture the sampler repeats the last texels by itself.
float2 cornerInside(float2 corner, float2 size, float2 textureSize)
{
    return select(size < textureSize, min(corner, size - 1.0), corner);
}

// The point psMain computes and the plane of its surface, for the points it looks at.
struct ShadedPoint
{
    float2 center;      // of its pixel of the G-buffer, in pixels
    float2 depthSlope;  // how the depth of the plane changes from a pixel to the next, to the right and down
    float viewDistance; // from the camera, along its axis
    float rayLength;    // of the ray from the camera through the pixel, up to z = -1 in view space
    float2 falloff;     // the weight of a surface at the distance d is falloff.x - falloff.y d², saturated
};

// A slice through a point: the plane that contains the direction toward the camera, the first axis of the
// slice, and a direction on the screen, which gives the second, perpendicular to the first.
struct Slice
{
    float2 direction;    // on the screen, in pixels: to the right and down
    float2 rayPerPixel;  // how the ray through a pixel changes one pixel farther along `direction`
    float depthPerPixel; // the same of the depth of the point's plane
};

// The cosine, with the direction toward the camera, of the direction from `point` to the surface seen `pixels`
// pixels away along the slice, on the side of its direction when positive: inside the image. With the distance
// it goes to `open`, the cosine of a horizon that nothing raises.
float horizonCosine(ShadedPoint point, Slice slice, float pixels, float open)
{
    // The texel of the depth there, and the center of the pixel of the G-buffer whose depth it holds: at half
    // resolution, the top-left one of its block.
    let texel = floor((point.center + slice.direction * pixels) / float(pushConstants.scale));
    let center = texel * float(pushConstants.scale) + 0.5;
    // The texel has the depth of that center, a little beside the slice: what counts is how much it is in
    // front of the point's plane, added to the depth of the plane on the slice. The depth of a plane changes
    // linearly across the image, so a plane never hides itself, whatever its slope. Where nothing was drawn
    // the depth is 0 and the surface comes out far beyond the radius.
    let depth = loadDepth(int2(texel)) - dot(point.depthSlope, center - point.center) +
                slice.depthPerPixel * pixels;
    // From the point to the surface, on the two axes of the slice.
    let distance = pushConstants.frame->nearPlane / max(depth, 1e-7);
    let offset = float2(distance * (slice.rayPerPixel.x * pixels - point.rayLength) +
                            point.viewDistance * point.rayLength,
                        distance * (slice.rayPerPixel.y * pixels));
    let distanceSquared = max(dot(offset, offset), 1e-12);
    let weight = saturate(point.falloff.x - point.falloff.y * distanceSquared);
    return lerp(open, offset.x * rsqrt(distanceSquared), weight);
}

// How many pixels away from `center` along `direction` the image ends, less half a pixel to stay inside.
float pixelsToEdge(float2 center, float2 direction)
{
    let last = float2(pushConstants.frame->sceneSize) - 0.5;
    let edge = select(direction > 0.0, last, float2(0.5));
    let pixels = (edge - center) / select(abs(direction) > 1e-6, direction, float2(1e-6));
    return min(pixels.x, pixels.y);
}

// acos within 5e-5, in fewer instructions than the built-in one (Abramowitz and Stegun, "Handbook of
// Mathematical Functions", 4.4.45). `x` is between 0 and 1; a little more, from a rounding, counts as 1.
float acosOfPositive(float x)
{
    return (((-0.0187293 * x + 0.0742610) * x - 0.2121144) * x + 1.5707288) * sqrt(max(1.0 - x, 0.0));
}

float acosApproximate(float x)
{
    let angle = acosOfPositive(abs(x));
    return x >= 0.0 ? angle : kPi - angle;
}

// The light that arrives in a slice between the direction toward the camera and one horizon, weighted by the
// cosine with the normal: with h the angle of the horizon and n the one of the normal projected onto the slice,
// the integral of cos(x - n) |sin x| from 0 to h,
//   1/4 (cos n + 2 h sin n - cos(2h - n)) = 1/2 (sin²h cos n + (h - sin h cos h) sin n).
// `normal` holds cos n and sin n times the length of the projected normal, which weighs the slice; sin n is
// positive when the normal leans toward this side.
float visibleArc(float cosHorizon, float2 normal)
{
    let cosine = clamp(cosHorizon, -1.0, 1.0);
    let sineSquared = 1.0 - cosine * cosine;
    return 0.5 * (sineSquared * normal.x + (acosApproximate(cosine) - sqrt(sineSquared) * cosine) * normal.y);
}

// Red: the part of the ambient light that reaches the pixel. Green: its depth, for the filter.
[shader("fragment")]
float2 psMain(float4 position : SV_Position) : SV_Target0
{
    let pixel = uint2(position.xy);
    let texel = int2(pixel * pushConstants.scale); // of the G-buffer
    // From a depth and normals as large as this image: at half resolution, of the surface of the block.
    let depth = loadDepth(int2(pixel));
    if (depth == 0.0)
    {
        return float2(1.0, 0.0); // nothing drawn here
    }
    let worldNormal =
        octahedralDecode(loadSample(pushConstants.normal, int2(pixel), 0, pushConstants.normalSamples > 1).xy);
    let normal = mul((float3x3)pushConstants.frame->viewFromWorld, worldNormal);

    // The rays from the camera through the pixels, in view space, up to z = -1: from a pixel to the next they
    // change by rayPerPixel. At depth 0, the far plane at infinity, the inverse of the projection gives the
    // direction of a ray, with z = -1 and w = 0 (math::perspectiveReverseZ).
    let viewFromClip = pushConstants.frame->viewFromClip;
    let topLeft = mul(viewFromClip, float4(-1.0, 1.0, 0.0, 1.0)).xy;
    let bottomRight = mul(viewFromClip, float4(1.0, -1.0, 0.0, 1.0)).xy;
    let rayPerPixel = (bottomRight - topLeft) / float2(pushConstants.frame->sceneSize);
    ShadedPoint point;
    point.center = float2(texel) + 0.5;
    point.viewDistance = pushConstants.frame->nearPlane / depth;
    let ray = float3(topLeft + point.center * rayPerPixel, -1.0);
    point.rayLength = length(ray);
    let toCamera = -ray / point.rayLength;
    // A normal that faces away from the camera, bent by a normal map, counts as almost perpendicular to it.
    let nDotV = max(dot(normal, toCamera), 0.01);
    point.depthSlope = -depth / (point.rayLength * nDotV) * rayPerPixel * normal.xy;
    point.falloff.x = 1.0 / (1.0 - kFalloffStart * kFalloffStart);
    point.falloff.y = point.falloff.x / (pushConstants.radius * pushConstants.radius);
    // The radius as the screen shows it at this distance, in pixels of the G-buffer.
    let radiusOnScreen = pushConstants.radius / (point.viewDistance * rayPerPixel.x);
    if (radiusOnScreen <= 1.0)
    {
        return float2(1.0, depth); // too far to see what is around the point
    }

    // Nine pairs, one for each pixel of the pattern, that cover evenly the directions and the distances.
    let cell = pixel % kPatternSize;
    let patternPixels = float(kPatternSize * kPatternSize);
    let rotation = float(cell.x + cell.y * kPatternSize) / patternPixels;
    let jitter = (float(cell.y + cell.x * kPatternSize) + 0.5) / patternPixels;

    var visible = 0.0;
    var whole = 0.0; // the same, with nothing in the way
    for (uint i = 0; i < pushConstants.sliceCount; ++i)
    {
        let angle = kPi * (float(i) + rotation) / float(pushConstants.sliceCount);
        Slice slice;
        slice.direction = float2(cos(angle), sin(angle));
        // The change of the ray along the slice's direction, and the normal, on the two axes of the slice: the
        // second is what is left of that change without its part toward the camera, made of unit length.
        let change = slice.direction * rayPerPixel; // its z is 0
        let towardCamera = dot(change, toCamera.xy);
        let across = sqrt(dot(change, change) - towardCamera * towardCamera);
        slice.rayPerPixel = float2(towardCamera, across);
        slice.depthPerPixel = dot(point.depthSlope, slice.direction);
        let projectedNormal = float2(nDotV, (dot(change, normal.xy) - towardCamera * nDotV) / across);
        let unitNormal = normalize(projectedNormal); // the cosine and the sine of its angle

        // The cosines of the two horizons. With nothing in the way they are 90 degrees from the normal: the
        // edges of the hemisphere above the surface.
        let openForward = -unitNormal.y;
        let openBackward = unitNormal.y;
        var horizonForward = openForward;
        var horizonBackward = openBackward;
        let limitForward = pixelsToEdge(point.center, slice.direction);
        let limitBackward = pixelsToEdge(point.center, -slice.direction);
        for (uint step = 0; step < pushConstants.stepCount; ++step)
        {
            // Squared, so that the points are closer together near the pixel, where the detail is; at least one
            // pixel away.
            let fraction = (float(step) + jitter) / float(pushConstants.stepCount);
            let pixels = 1.0 + fraction * fraction * (radiusOnScreen - 1.0);
            // Beyond the edge of the image the points move back onto its last pixel.
            horizonForward =
                max(horizonForward, horizonCosine(point, slice, min(pixels, limitForward), openForward));
            horizonBackward =
                max(horizonBackward, horizonCosine(point, slice, -min(pixels, limitBackward), openBackward));
        }
        // On the edge itself that is the pixel of the point: nothing to see on that side.
        horizonForward = limitForward >= 1.0 ? horizonForward : openForward;
        horizonBackward = limitBackward >= 1.0 ? horizonBackward : openBackward;
        visible += visibleArc(horizonForward, projectedNormal) +
                   visibleArc(horizonBackward, float2(projectedNormal.x, -projectedNormal.y));
        let angleNormal = acosOfPositive(unitNormal.x);
        whole += projectedNormal.x + angleNormal * abs(projectedNormal.y);
    }
    // Over all the directions `whole` averages 1, but over a few slices it does not: dividing by it, a surface
    // with nothing around gets exactly 1 at every pixel, whichever slices it looked at.
    return float2(saturate(visible / whole), depth);
}

// The difference with the smaller absolute value.
float smallerStep(float a, float b)
{
    return abs(a) < abs(b) ? a : b;
}

// What psFilter needs to weigh the pixels of the source, and its sums.
struct Window
{
    float depth;  // of the pixel
    float2 slope; // how the depth changes from a pixel of the source to the next, on the surface of the pixel
    float sum;
    float weights;
};

// Adds to `window` four pixels of the source, from the gathers of its two channels, whose texels come in the
// order (0, 1), (1, 1), (1, 0), (0, 0). `offset` is where the first column and row are from the pixel.
void addQuad(inout Window window, float4 visibility, float4 depth, float2 offset)
{
    let x = offset.x + float4(0.0, 1.0, 1.0, 0.0);
    let y = offset.y + float4(1.0, 1.0, 0.0, 0.0);
    // The window: on each axis the four pixels from -1 to 2 weigh 1, 1, 1 and 0.
    let area = saturate(2.0 - abs(x)) * saturate(2.0 - abs(y));
    // Compared with the depth that the plane of this pixel's surface would have there.
    let expected = window.depth + window.slope.x * x + window.slope.y * y;
    let weight = area * saturate(1.0 - abs(depth - expected) / (window.depth * kDepthTolerance));
    window.sum += dot(visibility, weight);
    window.weights += dot(weight, float4(1.0));
}

// The depth at `texel` of the depth texture `texture`, of which the image takes `size` texels out of
// `textureSize`, and how it changes from a texel to the next on the surface there: on each axis, the smaller of the differences with the two neighbors, since
// across an edge the difference is large. The depth of a plane changes linearly across the image (it is the
// inverse of a distance). At the edges of the image only one neighbor is inside. Two gathers: two blocks of
// 2 x 2 texels that share the one of `texel`.
float depthAndSlope(uint texture, float2 texel, float2 size, float2 textureSize, out float2 slope)
{
    let nearest = gSamplers[kSamplerNearestClamp];
    let before = gTextures[texture].Gather(nearest, texel / textureSize);
    let after = gTextures[texture].Gather(nearest, (texel + 1.0) / textureSize);
    let depth = before.y;
    static const float kNoNeighbor = 1e9;
    let left = texel.x > 0.0 ? depth - before.x : kNoNeighbor;
    let right = texel.x < size.x - 1.0 ? after.z - depth : kNoNeighbor;
    let up = texel.y > 0.0 ? depth - before.z : kNoNeighbor;
    let down = texel.y < size.y - 1.0 ? after.x - depth : kNoNeighbor;
    slope = float2(smallerStep(left, right), smallerStep(up, down));
    return depth;
}

// The weight of a point of a weighted average below kMinWeight: where none of the points is on the surface of
// the pixel, as for a thin object that has no pixel of its own at half resolution, nothing occludes it.
static const float kMinWeight = 1e-4;

// The average of a window of 3 x 3 pixels of the source, which cancels the pattern, at the resolution of
// psMain's image: the depth is as large. Reads with gathers, four texels at a time, because on the minimum GPU
// the pass costs half as much as one read for each texel: the depth of the pixel and of its neighbors, and from
// the source a window of 4 x 4 pixels whose last column and row weigh nothing.
[shader("fragment")]
float psFilter(float4 position : SV_Position) : SV_Target0
{
    let nearest = gSamplers[kSamplerNearestClamp];
    let texel = floor(position.xy);
    let size = imageSize();
    let textureSize = imageTextureSize();
    Window window;
    window.depth = depthAndSlope(imageDepth(), texel, size, textureSize, window.slope);
    if (window.depth == 0.0)
    {
        return 1.0; // nothing drawn here
    }
    window.sum = 0.0;
    window.weights = 0.0;
    for (int i = 0; i < 4; ++i)
    {
        // Between the texels of the block.
        let middle = texel + float2(float(i & 1), float(i >> 1)) * 2.0;
        let inside = cornerInside(middle, size, textureSize);
        let corner = inside - texel;
        let uv = inside / textureSize;
        addQuad(window, gTextures[pushConstants.source].GatherRed(nearest, uv),
                gTextures[pushConstants.source].GatherGreen(nearest, uv), corner - 1.0);
    }
    let visibility = (window.sum + kMinWeight) / (window.weights + kMinWeight);
    return pow(visibility, pushConstants.intensity);
}

// What psDepth writes for each block of 2 x 2 pixels of the G-buffer: blockSurface's depth and normal.
struct BlockSurface
{
    float depth : SV_Target0;
    float2 normal : SV_Target1;
};

// At half resolution, the first pass: for each block of 2 x 2 pixels of the G-buffer, the depth of its surface
// at the top-left pixel, the one psMain computes for, and its normal.
[shader("fragment")]
BlockSurface psDepth(float4 position : SV_Position)
{
    BlockSurface output;
    output.depth = blockSurface(uint2(position.xy) * 2, output.normal);
    return output;
}

// At half resolution, the last pass: each pixel of the G-buffer takes the filtered image of the 2 x 2 pixels
// of half resolution around it, weighted by how near they are, as a bilinear filter, and by how near their
// depth is to the plane of its surface, so that it never takes the occlusion of another surface. A pixel at
// the top-left of its block falls on one of them, and gets it as it is; the others fall between two or four.
[shader("fragment")]
float psUpsample(float4 position : SV_Position) : SV_Target0
{
    let nearest = gSamplers[kSamplerNearestClamp];
    let texel = floor(position.xy);
    var slope: float2;
    let depth = depthAndSlope(pushConstants.depth, texel, float2(pushConstants.frame->sceneSize),
                              float2(pushConstants.frame->textureSize), slope);
    if (depth == 0.0)
    {
        return 1.0; // nothing drawn here
    }
    // The pixel of half resolution at the top-left of the pixel, and how far the pixel is from it toward the
    // next one: 0 or 0.5 on each axis.
    let textureSize = imageTextureSize();
    let corner = cornerInside(floor(texel * 0.5) + 1.0, imageSize(), textureSize); // that the four share
    let base = corner - 1.0;
    let between = texel * 0.5 - base; // at the edge of the image, up to 1.5: only the last texels count
    let uv = corner / textureSize;
    let visibility = gTextures[pushConstants.source].GatherRed(nearest, uv);
    let halfDepth = gTextures[pushConstants.halfDepth].GatherRed(nearest, uv);
    // The gathers' texels come in the order (0, 1), (1, 1), (1, 0), (0, 0) from `base`.
    let x = float4(0.0, 1.0, 1.0, 0.0);
    let y = float4(1.0, 1.0, 0.0, 0.0);
    let area = lerp(1.0 - x, x, saturate(between.x)) * lerp(1.0 - y, y, saturate(between.y));
    // Each holds the depth, at the pixel of the G-buffer at twice its position, of the surface of its block.
    let expected = depth + slope.x * (2.0 * (x - between.x)) + slope.y * (2.0 * (y - between.y));
    let weight = area * saturate(1.0 - abs(halfDepth - expected) / (depth * kDepthTolerance));
    let average = (dot(visibility, weight) + kMinWeight) / (dot(weight, float4(1.0)) + kMinWeight);
    return pow(average, pushConstants.intensity);
}
