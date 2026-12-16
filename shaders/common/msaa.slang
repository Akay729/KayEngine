// SPDX-License-Identifier: MIT
// The G-buffer with more than one sample per pixel (MSAA, render::AntiAliasing::Msaa), as the passes that read
// it see it: which pixels lie on the edges of the surfaces, where the samples must be computed one by one.
// shaders/lighting.slang computes those pixels sample by sample, shaders/gbuffer_view.slang shows them (the
// view "MSAA edges"). Import it with `import common.msaa;`.
module msaa;

import common.bindless;

// The textures of a multisampled G-buffer (Device::textureIndex, in gTexturesMultisampled), and its samples.
public struct MultisampledGBuffer
{
    public uint albedo;
    public uint normal;
    public uint material;
    public uint depth;
    public uint samples; // 2, 4 or 8
};

// Where sample `sampleIndex` of a pixel of `samples` samples lies, from the pixel's top-left corner, in
// pixels: Vulkan's standard locations (standardSampleLocations, which the GPUs of the engine have).
public float2 samplePosition(uint samples, uint sampleIndex)
{
    static const float2 kTwo[2] = { float2(0.75, 0.75), float2(0.25, 0.25) };
    static const float2 kFour[4] = { float2(0.375, 0.125), float2(0.875, 0.375), float2(0.125, 0.625),
                                     float2(0.625, 0.875) };
    static const float2 kEight[8] = { float2(0.5625, 0.3125), float2(0.4375, 0.6875), float2(0.8125, 0.5625),
                                      float2(0.3125, 0.1875), float2(0.1875, 0.8125), float2(0.0625, 0.4375),
                                      float2(0.6875, 0.9375), float2(0.9375, 0.0625) };
    switch (samples)
    {
        case 2:
            return kTwo[sampleIndex & 1];
        case 4:
            return kFour[sampleIndex & 3];
        case 8:
            return kEight[sampleIndex & 7];
        default:
            return float2(0.5);
    }
}

// How far apart the normals of two samples, octahedral, may be and still belong to one surface: about one
// degree.
static const float kNormalTolerance = 0.01;
// The same for the roughness and the metallic, and for each channel of the albedo: about 5 steps of 255.
static const float kMaterialTolerance = 0.02;
// The same for the depth, relative: a 2% step in the distance from the camera.
static const float kDepthTolerance = 0.02;

// True when the samples of the pixel at `texel` hold different surfaces, which the light must compute one by
// one. The pass "GBuffer" runs one fragment per pixel and triangle, which writes the same values into every
// sample it covers, and marks them in the alpha of the material when it leaves some of the pixel's samples to
// other fragments. A marked pixel lies on the edge of a triangle, which is not always the edge of a surface:
// inside a mesh two triangles share the pixel and see the same material, normal and distance. So a marked pixel
// is an edge only if its samples differ in one of those. Where two meshes cross, the fragments cover the whole
// pixel and the depth test splits it: there nothing is marked, and the normals or the materials differ.
public bool isEdgePixel(MultisampledGBuffer gbuffer, int2 texel)
{
    let normal = gTexturesMultisampled[gbuffer.normal].Load(texel, 0).xy;
    let material = gTexturesMultisampled[gbuffer.material].Load(texel, 0);
    var marked = material.a > 0.5;
    for (uint i = 1; i < gbuffer.samples; ++i)
    {
        let sampleIndex = int(i);
        let sampleMaterial = gTexturesMultisampled[gbuffer.material].Load(texel, sampleIndex);
        let normalDifference = abs(gTexturesMultisampled[gbuffer.normal].Load(texel, sampleIndex).xy - normal);
        let materialDifference = abs(sampleMaterial.rg - material.rg);
        if (max(normalDifference.x, normalDifference.y) > kNormalTolerance ||
            max(materialDifference.x, materialDifference.y) > kMaterialTolerance)
        {
            return true;
        }
        marked = marked || sampleMaterial.a > 0.5;
    }
    if (!marked)
    {
        return false; // one fragment, or fragments that cover the whole pixel with the same surface
    }
    let albedo = gTexturesMultisampled[gbuffer.albedo].Load(texel, 0).rgb;
    let depth = gTexturesMultisampled[gbuffer.depth].Load(texel, 0).r;
    for (uint i = 1; i < gbuffer.samples; ++i)
    {
        let sampleIndex = int(i);
        let albedoDifference = abs(gTexturesMultisampled[gbuffer.albedo].Load(texel, sampleIndex).rgb - albedo);
        let sampleDepth = gTexturesMultisampled[gbuffer.depth].Load(texel, sampleIndex).r;
        // Reversed Z: the depth is the inverse of the distance, and 0 where nothing was drawn, which differs
        // from every surface.
        let depthDifference = abs(sampleDepth - depth) / max(max(sampleDepth, depth), 1e-30);
        if (max(albedoDifference.x, max(albedoDifference.y, albedoDifference.z)) > kMaterialTolerance ||
            depthDifference > kDepthTolerance)
        {
            return true;
        }
    }
    return false;
}
