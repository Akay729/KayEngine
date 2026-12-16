// SPDX-License-Identifier: MIT
// The ambient occlusion computed every frame from the depth and the normals of the G-buffer
// (render::AmbientOcclusionPass): how much of the light that arrives from everywhere reaches each point, from 1
// (nothing in the way) to 0. Two full-screen triangles:
//
// - psMain, the pass "AmbientOcclusion": GTAO (Jimenez, Wu, Pesce and Jarabo, "Practical Real-Time Strategies
//   for Accurate Indirect Occlusion", 2016). Around each pixel it looks at a few slices: planes that contain
//   the direction toward the camera and a direction on the screen. On both sides of each slice it finds the
//   horizon, the highest direction that the surfaces within the radius hide, and integrates in closed form the
//   light that arrives between the two horizons, weighted by its cosine with the normal.
// - psFilter, the pass "AmbientOcclusionFilter": removes the noise of the few slices, without mixing surfaces
//   at different depths, and brings an image at half resolution to the full one.
//
// It sees what the screen shows: a surface outside the image, or hidden behind another, occludes nothing.

import common.bindless;
import common.frame;
import common.gbuffer;
import common.math;

// Scalar layout, 48 bytes: frame at 0, depth at 8, normal at 12, source at 16, scale at 20, sliceCount at 24,
// stepCount at 28, radius at 32, intensity at 36, normalSamples at 40. Mirrored by
// AmbientOcclusionPushConstants in engine/render/src/GpuTypes.h.
struct PushConstants
{
    FrameConstants* frame; // the constants of the frame that drew the G-buffer: camera and image size
    uint depth;            // Device::textureIndex of the targets of the G-buffer
    uint normal;           // psMain
    uint source;           // psFilter: the same of the image psMain drew
    uint scale;            // pixels of the G-buffer for each pixel of psMain's image, on each side: 1 or 2
    uint sliceCount;       // psMain: slices for each pixel
    uint stepCount;        // psMain: points looked at on each side of a slice
    float radius;          // psMain: meters; what is farther occludes nothing
    float intensity;       // psFilter: exponent of the result
    uint normalSamples;    // psMain: of the normal target; with MSAA it reads sample 0, as the depth has
    uint unused;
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

float loadDepth(int2 texel)
{
    return gTextures[pushConstants.depth].Load(int3(texel, 0)).r;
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
    let corner = floor(point.center + slice.direction * pixels); // of the texel there
    // The texel has the depth of its center, a little beside the slice: what counts is how much it is in
    // front of the point's plane, added to the depth of the plane on the slice. The depth of a plane changes
    // linearly across the image, so a plane never hides itself, whatever its slope. Where nothing was drawn
    // the depth is 0 and the surface comes out far beyond the radius.
    let depth = loadDepth(int2(corner)) - dot(point.depthSlope, corner + 0.5 - point.center) +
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
    let texel = int2(pixel * pushConstants.scale);
    let depth = loadDepth(texel);
    if (depth == 0.0)
    {
        return float2(1.0, 0.0); // nothing drawn here
    }
    let worldNormal =
        octahedralDecode(loadSample(pushConstants.normal, texel, 0, pushConstants.normalSamples > 1).xy);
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
    float depth;    // of the pixel
    float2 slope;   // how the depth changes from a pixel of the source to the next, on the surface of the pixel
    float2 between; // where the pixel is between two of the source, from 0 to 1
    float sum;
    float weights;
};

// Adds to `window` four pixels of the source, from the gathers of its two channels, whose texels come in the
// order (0, 1), (1, 1), (1, 0), (0, 0). `offset` is where the first column and row are from the pixel.
void addQuad(inout Window window, float4 visibility, float4 depth, float2 offset)
{
    let x = offset.x + float4(0.0, 1.0, 1.0, 0.0);
    let y = offset.y + float4(1.0, 1.0, 0.0, 0.0);
    // The window: on each axis the four pixels from -1 to 2 weigh 1 - between, 1, 1 and between.
    let area = saturate(2.0 - abs(x - window.between.x)) * saturate(2.0 - abs(y - window.between.y));
    // Compared with the depth that the plane of this pixel's surface would have there.
    let expected =
        window.depth + window.slope.x * (x - window.between.x) + window.slope.y * (y - window.between.y);
    let weight = area * saturate(1.0 - abs(depth - expected) / (window.depth * kDepthTolerance));
    window.sum += dot(visibility, weight);
    window.weights += dot(weight, float4(1.0));
}

// Reads with gathers, four texels at a time, because on the minimum GPU the pass costs half as much as one
// read for each texel: from the G-buffer the depth of the pixel and of its neighbors, from the source a window
// of 4 x 4 pixels.
[shader("fragment")]
float psFilter(float4 position : SV_Position) : SV_Target0
{
    let nearest = gSamplers[kSamplerNearestClamp];
    let texel = floor(position.xy);
    let sceneSize = float2(pushConstants.frame->sceneSize);
    // Two blocks of 2 x 2 texels that share the one of the pixel.
    let before = gTextures[pushConstants.depth].Gather(nearest, texel / sceneSize);
    let after = gTextures[pushConstants.depth].Gather(nearest, (texel + 1.0) / sceneSize);
    let depth = before.y;
    if (depth == 0.0)
    {
        return 1.0; // nothing drawn here
    }
    // How the depth changes from a pixel to the next on this surface: on each axis, the smaller of the
    // differences with the two neighbors, since across an edge the difference is large. The depth of a plane
    // changes linearly across the image (it is the inverse of a distance). At the edges of the image only one
    // neighbor is inside.
    static const float kNoNeighbor = 1e9;
    let left = texel.x > 0.0 ? depth - before.x : kNoNeighbor;
    let right = texel.x < sceneSize.x - 1.0 ? after.z - depth : kNoNeighbor;
    let up = texel.y > 0.0 ? depth - before.z : kNoNeighbor;
    let down = texel.y < sceneSize.y - 1.0 ? after.x - depth : kNoNeighbor;

    // The average of a window of 3 x 3 pixels of the source, which cancels the pattern. At half resolution the
    // odd pixels fall between two of the source: they take the average of the windows around both, so the
    // image stays smooth.
    let scale = float(pushConstants.scale);
    let sourceSize = floor((sceneSize + scale - 1.0) / scale);
    let base = floor(texel / scale);
    Window window;
    window.depth = depth;
    window.slope = float2(smallerStep(left, right), smallerStep(up, down)) * scale;
    window.between = texel / scale - base;
    window.sum = 0.0;
    window.weights = 0.0;
    for (int i = 0; i < 4; ++i)
    {
        let corner = float2(float(i & 1), float(i >> 1)) * 2.0; // between the texels of the block
        let uv = (base + corner) / sourceSize;
        addQuad(window, gTextures[pushConstants.source].GatherRed(nearest, uv),
                gTextures[pushConstants.source].GatherGreen(nearest, uv), corner - 1.0);
    }
    // At half resolution a thin object can have no pixel of its own in the source: nothing occludes it.
    static const float kMinWeight = 1e-4;
    let visibility = (window.sum + kMinWeight) / (window.weights + kMinWeight);
    return pow(visibility, pushConstants.intensity);
}
