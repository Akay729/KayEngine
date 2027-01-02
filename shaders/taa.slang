// SPDX-License-Identifier: MIT
// The pass "TAA" of render::Renderer (render::TaaPass): the temporal antialiasing. Every frame the projection
// moves by a fraction of a pixel (the jitter, render::jitterOffset), so the pixels of successive frames see
// different points of their area. This pass blends the current frame, hdr, with the history, the image it
// wrote in the frame before, read where each pixel's surface was then (the velocity of the pass "GBuffer").
// What it writes is both the image the frame shows and the history of the next frame. After Karis, "High
// Quality Temporal Supersampling" (SIGGRAPH 2014), and Salvi, "An Excursion in Temporal Supersampling" (GDC
// 2016).
//
// A compute shader: each group of 8 x 8 pixels reads the current frame and the depth of its tile, with a pixel
// of border, once into shared memory, converted once, and each pixel takes its 3 x 3 neighbors from there. As a
// full-screen triangle every pixel read and converted its nine neighbors itself; on the Radeon 610M the pass
// went from 3.3 to 2.3 ms with a still camera, and to 2.6 ms with a moving one (measured on 16 December 2026).
//
// csMain blends a frame as large as the output. csUpscale does it with a smaller one, and brings it to the size
// of the output: each frame gives every pixel of the output what its nearest samples saw, the more the nearer
// they fell, and over the frames the jitter puts a sample on all of them.

import common.bindless;
import common.exposure;
import common.frame;

// Scalar layout, 128 bytes: frame at 0, currentTexture at 8, historyTexture at 12, velocityTexture at 16,
// depthTexture at 20, outputTexture at 24, exposure at 28, currentWeight at 32, filterWeights at 36,
// historyFromClip at 72, cameraMoved at 120, reactiveTexture at 124. Mirrored by TaaPushConstants in
// engine/render/src/GpuTypes.h.
struct PushConstants
{
    FrameConstants* frame; // FrameConstantsBuffer::write: the size of the image
    uint currentTexture;  // Device::textureIndex of hdr
    uint historyTexture;  // of the image this pass wrote in the frame before, as large as the output
    uint velocityTexture; // of the velocity of the pass "GBuffer"
    uint depthTexture;    // of the depth of the G-buffer
    uint outputTexture;   // of the image written, a storage texture: as large as hdr, or larger for csUpscale
    // About the exposure of the frame before: it says how bright a color is on the screen, for compress.
    float exposure;
    // How much the current frame counts: 1 without a history, then less and less down to
    // TaaPass::kCurrentWeight.
    float currentWeight;
    // The weights of the 3 x 3 neighbors, row by row from the top left, that rebuild the current frame at the
    // center of the pixel: the same for every pixel, from the jitter (render::taaFilterWeights). csMain only.
    float filterWeights[9];
    // Three rows that take a point of this frame's clip space, with the jitter, to where the history has it
    // if it stands still: u, v and w, with the texture coordinates (u, v) / w
    // (TaaParams::previousClipFromClip).
    float4 historyFromClip[3];
    uint cameraMoved; // 0: what stands still has no velocity, and historyFromClip is not set
    // Of how much of each pixel the transparent surfaces cover (shaders/forward.slang), or kNoTexture when
    // there are none, or nothing has moved.
    uint reactiveTexture;
};

[[vk::push_constant]]
PushConstants pushConstants;

// Colors are compared and blended after a curve that keeps them below 1 (Karis 2014), which weighs each by
// the inverse of its brightness on the screen: a lamp that covers a pixel in one frame out of eight does not
// outshine the other seven. expand undoes compress.
float3 compress(float3 color, float exposure)
{
    return color / (1.0 + luminanceOf(color) * exposure);
}

float3 expand(float3 color, float exposure)
{
    return color / max(1.0 - luminanceOf(color) * exposure, 1e-4);
}

// YCoCg separates the brightness from the color: the box of the neighbors is tighter there than in RGB.
float3 rgbToYCoCg(float3 color)
{
    return float3(dot(color, float3(0.25, 0.5, 0.25)), dot(color, float3(0.5, 0.0, -0.5)),
                  dot(color, float3(-0.25, 0.5, -0.25)));
}

float3 yCoCgToRgb(float3 color)
{
    return float3(color.x + color.y - color.z, color.x + color.z, color.x - color.y - color.z);
}

// One bilinear read of mip level 0.
float3 sampleLevelZero(uint texture, float2 uv)
{
    return gTextures[NonUniformResourceIndex(texture)].SampleLevel(gSamplers[kSamplerLinearClamp], uv, 0.0).rgb;
}

// The history at `uv` through a Catmull-Rom filter, which keeps it sharp where a bilinear one would blur it a
// little more at every frame: 5 bilinear reads, without the four corners of the 4 x 4 texels, whose weights are
// small. Never negative.
float3 sampleCatmullRom(uint texture, float2 uv, float2 size)
{
    let position = uv * size;
    let center = floor(position - 0.5) + 0.5;
    let f = position - center;
    let w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    let w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    let w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    let w3 = f * f * (-0.5 + 0.5 * f);
    let w12 = w1 + w2;
    let texel = 1.0 / size;
    let uv0 = (center - 1.0) * texel;
    let uv3 = (center + 2.0) * texel;
    let uv12 = (center + w2 / w12) * texel;
    var result = sampleLevelZero(texture, float2(uv12.x, uv0.y)) * (w12.x * w0.y);
    result += sampleLevelZero(texture, float2(uv0.x, uv12.y)) * (w0.x * w12.y);
    result += sampleLevelZero(texture, uv12) * (w12.x * w12.y);
    result += sampleLevelZero(texture, float2(uv3.x, uv12.y)) * (w3.x * w12.y);
    result += sampleLevelZero(texture, float2(uv12.x, uv3.y)) * (w12.x * w3.y);
    let weight = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return max(result / weight, 0.0);
}

// Moves `color` toward the center of the box until it is inside (Playdead, "Temporal Reprojection
// Anti-Aliasing in INSIDE", GDC 2016): the history keeps its direction from the center, and loses only what
// the current neighbors cannot explain.
float3 clipToBox(float3 color, float3 boxMin, float3 boxMax)
{
    let center = 0.5 * (boxMax + boxMin);
    let extent = 0.5 * (boxMax - boxMin) + 1e-6;
    let offset = color - center;
    let units = abs(offset / extent);
    let largest = max(units.x, max(units.y, units.z));
    return largest > 1.0 ? center + offset / largest : color;
}

// How far from the mean of the neighbors, in standard deviations, the history may stay (Salvi 2016). With 1 the
// edges of a still room flickered more: with 1.5, the current frame at 5% and the filter, the pixels that change
// by 8 levels out of 255 or more between two frames went from 1.44% to 0.18% (measured), and a cube moving over a
// still background still leaves no trail (tests/render/TaaTests.cpp).
static const float kVarianceClip = 1.5;

static const int kGroupSize = 8;
static const int kTileSize = kGroupSize + 2; // the group's pixels and one of border on every side

// The tile of the group: the current frame compressed and in YCoCg, and the depth.
groupshared float3 tileColors[kTileSize * kTileSize];
groupshared float tileDepths[kTileSize * kTileSize];

// The lock of a detail thinner than a pixel (after the locks of AMD FidelityFX Super Resolution 2). The jitter
// sees such a detail in some frames only: in the others none of the neighbors has it, the box does not
// explain the history, and clipping would wipe the detail out, to bring it back a few frames later, which
// flickered. A still pixel where the current frame has a thin detail, brighter or darker than both its
// neighbors along a direction, locks its history; while locked, in the frames where the detail is missing the
// history is kept as it is. Where the detail is there the box has it, and the history is clipped as usual: a
// change of the light still reaches it. The lock lasts kLockFrames frames after the detail was last seen,
// more than the eight points of the jitter, and is lost at once wherever something moves. It holds the history
// only while that lies between what the pixel shows now and the detail (Lock.holds): the edge of a shadow that
// moves over a still floor also looks like a thin detail for a frame, and left dots behind it.
static const uint kLockFrames = 15;
// The exponent of a float whose lock lasts no more: with one frame it is that of 2^-13.
static const uint kLockExponent = 113;

struct Lock
{
    uint frames = 0;    // for which it still holds; 0 for no lock
    float detail = 0.0; // the brightness (Y) of the detail, compressed

    // Whether the history, `history` bright, is that of the detail over what the pixel shows now, `center`. A
    // detail that only some of the points of the jitter see leaves a part of its brightness: a history nearer to
    // the detail than to the pixel is of something larger, which has gone. But for the first `grace` frames
    // after the detail was last seen: with a 3D image smaller than the output, a detail as large as a pixel of
    // the output gets all of its brightness and is still missing from some frames.
    bool holds(float history, float center, uint grace)
    {
        let contrast = detail - center;
        let offset = history - center;
        return frames > 0 && offset * contrast > 0.0 &&
               abs(offset) < abs(contrast) * (frames + grace >= kLockFrames ? 1.2 : 0.5);
    }

    // The lock as the alpha of the history holds it, which nothing else reads: a number that 16 bits hold as it
    // is, with the frames in the exponent and the root of the brightness in the mantissa. 0 for none.
    float pack()
    {
        if (frames == 0)
        {
            return 0.0;
        }
        let brightness = sqrt(saturate(detail * pushConstants.exposure * 0.25));
        return asfloat(((frames + kLockExponent) << 23) | (uint(brightness * 1023.0 + 0.5) << 13));
    }

    static Lock unpack(float alpha)
    {
        var lock = Lock();
        let bits = asuint(alpha);
        if (bits != 0)
        {
            let brightness = float((bits >> 13) & 0x3ff) / 1023.0;
            lock.frames = (bits >> 23) - kLockExponent;
            lock.detail = brightness * brightness * 4.0 / max(pushConstants.exposure, 1e-20);
        }
        return lock;
    }

    // The lock of the next frame: `ridge` when this one sees the detail, `center` bright.
    Lock next(bool ridge, float center)
    {
        var lock = Lock();
        lock.frames = ridge ? kLockFrames : max(frames, 1u) - 1;
        lock.detail = ridge ? center : detail;
        return lock;
    }
};
// How far, relative to the brightest of the three, the center must stand out from both its neighbors.
static const float kRidgeContrast = 0.1;

// Whether `center` stands out from both `a` and `b`, the neighbors on its two sides, all brightness (Y).
bool isRidge(float center, float a, float b)
{
    let toA = center - a;
    let toB = center - b;
    return toA * toB > 0.0 && min(abs(toA), abs(toB)) > kRidgeContrast * max(center, max(a, b));
}

// How much the current frame counts at least where transparent surfaces cover the whole pixel; less in proportion
// where they cover less. The pixel shows them together with what is behind, which moves in another way: the
// history is right for the surface behind, and wrong for what is in front. With half, the error under a moving
// glass went from 0.02 to 0.004 (tests/render/TransparentTests.cpp), and some of the antialiasing stays. Where
// the glass has just left, clipping the history is enough.
static const float kReactiveWeight = 0.5;

// The velocity that the pass "GBuffer" leaves where a surface stands still, and where nothing is drawn
// (render::kVelocityFromDepth): the pass computes it from the depth (stillVelocity).
static const float kVelocityFromDepth = -4.0;
// The velocity of a surface that was behind the camera in the frame before, as the pass "GBuffer" writes it:
// more than the whole image, so there is no history.
static const float kNoHistoryVelocity = 2.0;

// The velocity of the surface that stands still at `texel`, at the reversed-Z `depth`: how far the cameras of
// this frame, without the jitter, and of the frame before see it apart, as the pass "GBuffer" computes it for
// what moves. The point is in the clip space of the projection with the jitter, which drew the depth; where
// nothing is drawn the depth is 0 and it is a direction, which the rotation of the camera alone moves. With
// a still camera exactly 0, as the pass "GBuffer" writes it, so the history is read with a single Load. The
// rows come from the CPU: on the Radeon 610M three matrices read from the frame constants for every pixel
// cost 3 ms at 1920 x 1080 (measured on 16 December 2026).
float2 stillVelocity(int2 texel, float depth, float2 size)
{
    if (pushConstants.cameraMoved == 0)
    {
        return float2(0.0);
    }
    let uv = (float2(texel) + 0.5) / size;
    let clip = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, depth, 1.0);
    let w = dot(pushConstants.historyFromClip[2], clip);
    if (w <= 1e-6)
    {
        return float2(kNoHistoryVelocity); // behind the camera of the frame before
    }
    let rows = pushConstants.historyFromClip;
    return uv - float2(dot(rows[0], clip), dot(rows[1], clip)) / w;
}

// Writes a pixel of the image of the frame, from a color compressed and in YCoCg, with its lock.
void writeOutput(int2 texel, float3 color, Lock lock)
{
    gStorageTexturesRgba16f[pushConstants.outputTexture][texel] =
        float4(expand(yCoCgToRgb(color), pushConstants.exposure), lock.pack());
}

// Fills the part of the tile that thread `threadIndex` of the group reads, from the pixel `origin` of the current
// frame on: outside the image, the pixels of its edge.
void readTile(int2 origin, int2 size, uint threadIndex)
{
    for (uint i = threadIndex; i < kTileSize * kTileSize; i += kGroupSize * kGroupSize)
    {
        let at = clamp(origin + int2(i % kTileSize, i / kTileSize), int2(0), size - 1);
        tileColors[i] = rgbToYCoCg(
            compress(gTextures[pushConstants.currentTexture].Load(int3(at, 0)).rgb, pushConstants.exposure));
        tileDepths[i] = gTextures[pushConstants.depthTexture].Load(int3(at, 0)).r;
    }
}

// How far the surface at pixel `nearest` of the current frame has moved, and its depth is `depth`.
float2 velocityAt(int2 nearest, float depth, int2 size)
{
    let velocity = gTextures[pushConstants.velocityTexture].Load(int3(nearest, 0)).xy;
    return velocity.x == kVelocityFromDepth ? stillVelocity(nearest, depth, float2(size)) : velocity;
}

// Whether the pixel at `index` of the tile is on a thin detail, along one of the four directions through it.
bool isOnRidge(int index)
{
    let center = tileColors[index].x;
    let up = index - kTileSize;
    let down = index + kTileSize;
    return isRidge(center, tileColors[up].x, tileColors[down].x) ||
           isRidge(center, tileColors[index - 1].x, tileColors[index + 1].x) ||
           isRidge(center, tileColors[up - 1].x, tileColors[down + 1].x) ||
           isRidge(center, tileColors[up + 1].x, tileColors[down - 1].x);
}

[shader("compute")]
[numthreads(kGroupSize, kGroupSize, 1)]
void csMain(uint3 groupId : SV_GroupID, uint3 threadId : SV_GroupThreadID, uint threadIndex : SV_GroupIndex)
{
    let size = int2(pushConstants.frame->sceneSize);
    let exposure = pushConstants.exposure;

    // The tile: 100 pixels for the 64 of the group, outside the image those of its edge.
    readTile(int2(groupId.xy) * kGroupSize - 1, size, threadIndex);
    GroupMemoryBarrierWithGroupSync();
    let texel = int2(groupId.xy) * kGroupSize + int2(threadId.xy);
    if (any(texel >= size))
    {
        return; // the groups of the right and bottom edges go past the image
    }

    // The 3 x 3 pixels of the current frame around: their mean and spread bound the history, and the nearest
    // surface among them gives the velocity (Karis 2014), so the edges of moving objects follow them. The
    // current frame is rebuilt at the center of the pixel from the same nine (filterWeights).
    var filtered = float3(0.0);
    var sum = float3(0.0);
    var sumOfSquares = float3(0.0);
    var nearestDepth = -1.0; // reversed Z: the largest is the nearest
    var nearestOffset = int2(0);
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            let tileIndex = (int(threadId.y) + 1 + y) * kTileSize + int(threadId.x) + 1 + x;
            let color = tileColors[tileIndex];
            filtered += color * pushConstants.filterWeights[(y + 1) * 3 + x + 1];
            sum += color;
            sumOfSquares += color * color;
            let depth = tileDepths[tileIndex];
            if (depth > nearestDepth)
            {
                nearestDepth = depth;
                nearestOffset = int2(x, y);
            }
        }
    }
    let center = tileColors[(int(threadId.y) + 1) * kTileSize + int(threadId.x) + 1];
    if (pushConstants.currentWeight >= 1.0)
    {
        writeOutput(texel, center, Lock()); // no history yet
        return;
    }

    // Where the surface was in the frame before. Outside the image, or behind the camera then (a velocity of
    // 2), there is no history.
    let nearest = clamp(texel + nearestOffset, int2(0), size - 1);
    let velocity = velocityAt(nearest, nearestDepth, size);
    let previousUv = (float2(texel) + 0.5) / float2(size) - velocity;
    if (any(previousUv < 0.0) || any(previousUv > 1.0))
    {
        writeOutput(texel, center, Lock());
        return;
    }
    // A still surface was at the center of the same pixel, where the Catmull-Rom filter gives the texel itself:
    // a single read, the same result. In a still room, every pixel.
    let still = all(velocity == 0.0);
    var historyRgb: float3;
    var lock = Lock();
    if (still)
    {
        let texelOfHistory = gTextures[pushConstants.historyTexture].Load(int3(texel, 0));
        historyRgb = texelOfHistory.rgb;
        lock = Lock.unpack(texelOfHistory.a);
    }
    else
    {
        historyRgb = sampleCatmullRom(pushConstants.historyTexture, previousUv, float2(size));
    }
    let history = rgbToYCoCg(compress(historyRgb, exposure));
    let mean = sum / 9.0;
    let deviation = sqrt(max(sumOfSquares / 9.0 - mean * mean, 0.0));
    let clipped = clipToBox(history, mean - kVarianceClip * deviation, mean + kVarianceClip * deviation);

    // The lock: a thin detail along one of the four directions through the center.
    let ridge = still && isOnRidge((int(threadId.y) + 1) * kTileSize + int(threadId.x) + 1);
    var reactive = 0.0;
    if (pushConstants.reactiveTexture != kNoTexture)
    {
        reactive = gTextures[pushConstants.reactiveTexture].Load(int3(texel, 0)).r;
    }
    let locked = still && reactive == 0.0;
    let kept = locked && !ridge && lock.holds(history.x, center.x, 0);
    let weight = max(pushConstants.currentWeight, reactive * kReactiveWeight);
    let blended = lerp(kept ? history : clipped, filtered, weight);
    writeOutput(texel, blended, locked ? lock.next(ridge, center.x) : Lock());
}

// How narrow the filter of csUpscale is, in pixels of the output, from half of each side to all of it: at half, a
// sample half a pixel from the center of a pixel of the output counts for 0.6 of one that falls on it. The more
// samples a frame has, the less one far from the center is needed.
static const float kUpscaleSharpnessAtHalf = 2.0;
static const float kUpscaleSharpness = 5.0;
// As kVarianceClip, for csUpscale: the samples of one frame are farther apart than the detail of the history,
// which a narrow box would take for an error. Where something moves, the box is what wipes the trails out.
static const float kUpscaleVarianceClip = 2.5;
static const float kUpscaleMovingVarianceClip = 1.75;
// How much more the current frame counts where something moves. There the history is filtered again at every
// frame, and with the weight of a still pixel it has become a blur before the new samples replace it: from half
// of each side, a walk through the room was 6.8 steps of 255 away from SSAA, and is 3.8 (measured).
static const float kUpscaleMovingWeight = 8.0;
// Lock.holds: the jitter has more points for a smaller image, and each sees a detail as large as a pixel of the
// output in about half of the frames.
static const uint kUpscaleLockGrace = 2;

[shader("compute")]
[numthreads(kGroupSize, kGroupSize, 1)]
void csUpscale(uint3 groupId : SV_GroupID, uint3 threadId : SV_GroupThreadID, uint threadIndex : SV_GroupIndex)
{
    let size = int2(pushConstants.frame->sceneSize);
    let exposure = pushConstants.exposure;
    uint outputWidth = 0;
    uint outputHeight = 0;
    gStorageTexturesRgba16f[pushConstants.outputTexture].GetDimensions(outputWidth, outputHeight);
    let outputSize = int2(int(outputWidth), int(outputHeight));
    let scale = float2(size) / float2(outputSize); // pixels of the current frame for one of the output: below 1

    // The 8 x 8 pixels of the output lie on 8 x 8 of the current frame at most.
    let groupOrigin = int2(groupId.xy) * kGroupSize;
    let tileOrigin = int2(floor((float2(groupOrigin) + 0.5) * scale)) - 1;
    readTile(tileOrigin, size, threadIndex);
    GroupMemoryBarrierWithGroupSync();
    let texel = groupOrigin + int2(threadId.xy);
    if (any(texel >= outputSize))
    {
        return;
    }

    // The center of the pixel on the current frame, and the pixel of that frame it falls on. The jitter has
    // moved the image: the sample of a pixel saw the point `jitter` before its center.
    let position = (float2(texel) + 0.5) * scale;
    let pixel = int2(floor(position));
    let tileIndex = (pixel.y - tileOrigin.y) * kTileSize + pixel.x - tileOrigin.x;
    let toSample = float2(pixel) + 0.5 - pushConstants.frame->jitter - position;
    let sharpness = lerp(kUpscaleSharpnessAtHalf, kUpscaleSharpness, saturate(2.0 * scale.x - 1.0));
    var filtered = float3(0.0); // from the samples nearest to the center, in pixels of the output
    var weights = 0.0;
    var nearestWeight = 0.0;
    var smooth = float3(0.0); // as a bilinear filter stretches the frame, for a pixel without a history
    var smoothWeights = 0.0;
    var sum = float3(0.0);
    var sumOfSquares = float3(0.0);
    var nearestDepth = -1.0; // reversed Z: the largest is the nearest
    var nearestOffset = int2(0);
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            let index = tileIndex + y * kTileSize + x;
            let color = tileColors[index];
            let offset = toSample + float2(float(x), float(y));
            let distance = offset / scale;
            let weight = exp(-sharpness * dot(distance, distance));
            filtered += color * weight;
            weights += weight;
            nearestWeight = max(nearestWeight, weight);
            let area = saturate(1.0 - abs(offset));
            smooth += color * (area.x * area.y);
            smoothWeights += area.x * area.y;
            sum += color;
            sumOfSquares += color * color;
            let depth = tileDepths[index];
            if (depth > nearestDepth)
            {
                nearestDepth = depth;
                nearestOffset = int2(x, y);
            }
        }
    }
    smooth /= max(smoothWeights, 1e-4);
    let nearest = clamp(pixel + nearestOffset, int2(0), size - 1);
    let velocity = pushConstants.currentWeight >= 1.0 ? float2(0.0) : velocityAt(nearest, nearestDepth, size);
    let previousUv = (float2(texel) + 0.5) / float2(outputSize) - velocity;
    if (pushConstants.currentWeight >= 1.0 || any(previousUv < 0.0) || any(previousUv > 1.0))
    {
        writeOutput(texel, smooth, Lock()); // no history
        return;
    }
    let still = all(velocity == 0.0);
    var historyRgb: float3;
    var lock = Lock();
    if (still)
    {
        let texelOfHistory = gTextures[pushConstants.historyTexture].Load(int3(texel, 0));
        historyRgb = texelOfHistory.rgb;
        lock = Lock.unpack(texelOfHistory.a);
    }
    else
    {
        historyRgb = sampleCatmullRom(pushConstants.historyTexture, previousUv, float2(outputSize));
    }
    let history = rgbToYCoCg(compress(historyRgb, exposure));
    let mean = sum / 9.0;
    let deviation = sqrt(max(sumOfSquares / 9.0 - mean * mean, 0.0));
    let extent = (still ? kUpscaleVarianceClip : kUpscaleMovingVarianceClip) * deviation;
    let clipped = clipToBox(history, mean - extent, mean + extent);
    let ridge = still && isOnRidge(tileIndex);
    var reactive = 0.0;
    if (pushConstants.reactiveTexture != kNoTexture)
    {
        reactive = gTextures[pushConstants.reactiveTexture].Load(int3(pixel, 0)).r;
    }
    let locked = still && reactive == 0.0;
    let kept = locked && !ridge && lock.holds(history.x, tileColors[tileIndex].x, kUpscaleLockGrace);
    // A frame with a sample near the center counts as much as in csMain, one without hardly changes the pixel.
    let frameWeight = min(pushConstants.currentWeight * (still ? 1.0 : kUpscaleMovingWeight), 1.0);
    let weight = max(frameWeight * nearestWeight, reactive * kReactiveWeight);
    let blended = lerp(kept ? history : clipped, filtered / max(weights, 1e-6), weight);
    writeOutput(texel, blended, locked ? lock.next(ridge, tileColors[tileIndex].x) : Lock());
}
