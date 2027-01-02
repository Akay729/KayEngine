// SPDX-License-Identifier: MIT
#include "kay/render/AmbientOcclusionPass.h"

#include <algorithm>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/rhi/CommandList.h"

namespace kay::render
{
namespace
{

// The image between the filter at half resolution and the upsampling: the filtered ambient occlusion, before
// the exponent of the intensity.
constexpr rhi::Format kHalfFilteredFormat = rhi::Format::R16Float;
// The copy of the depth at half resolution: as precise as the G-buffer's, which a plane needs not to hide
// itself.
constexpr rhi::Format kHalfDepthFormat = rhi::Format::R32Float;

// The points around each pixel: `slices` directions, `steps` points on each side of each.
struct Samples
{
    u32 slices = 0;
    u32 steps = 0;
};

// The levels of XeGTAO.
[[nodiscard]] Samples samplesOf(AmbientOcclusionQuality quality)
{
    switch (quality)
    {
        case AmbientOcclusionQuality::Low:
            return {1, 2};
        case AmbientOcclusionQuality::Medium:
            return {2, 2};
        case AmbientOcclusionQuality::High:
            return {3, 3};
        case AmbientOcclusionQuality::Ultra:
            return {9, 3};
    }
    KAY_UNREACHABLE();
    return {2, 2};
}

// One pixel for each block of scale x scale pixels of `size`, also where the block is cut by the edge of the
// image.
[[nodiscard]] platform::Extent2D scaledSize(platform::Extent2D size, u32 scale)
{
    return {(size.width + scale - 1) / scale, (size.height + scale - 1) / scale};
}

// The push constants that every pass shares.
[[nodiscard]] AmbientOcclusionPushConstants
constantsOf(u64 frameConstants, const AmbientOcclusionSettings& settings, u32 normalSamples)
{
    const Samples samples = samplesOf(settings.quality);
    AmbientOcclusionPushConstants constants;
    constants.frame = frameConstants;
    constants.scale = settings.halfResolution ? 2 : 1;
    constants.sliceCount = samples.slices;
    constants.stepCount = samples.steps;
    constants.radius = std::clamp(settings.radius, AmbientOcclusionSettings::kMinRadius,
                                  AmbientOcclusionSettings::kMaxRadius);
    constants.intensity = std::clamp(settings.intensity, 0.0f, AmbientOcclusionSettings::kMaxIntensity);
    constants.normalSamples = normalSamples;
    return constants;
}

// A full-screen pass of the shader with the fragment shader `entryPoint`, into images of `formats`.
[[nodiscard]] rhi::PipelineHandle createPipeline(rhi::Device& device, const AmbientOcclusionPassDesc& desc,
                                                 const char* entryPoint,
                                                 std::initializer_list<rhi::Format> formats,
                                                 std::string_view name)
{
    rhi::GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.shader = desc.shader;
    pipelineDesc.shaderPath = desc.shaderPath;
    pipelineDesc.fragmentEntryPoint = entryPoint;
    pipelineDesc.colorFormats = formats;
    pipelineDesc.cullMode = rhi::CullMode::None;
    pipelineDesc.debugName = std::string(name);
    return device.createGraphicsPipeline(pipelineDesc);
}

} // namespace

std::optional<AmbientOcclusionPass> AmbientOcclusionPass::create(rhi::Device& device,
                                                                 const AmbientOcclusionPassDesc& desc)
{
    Pipelines pipelines;
    pipelines.main = createPipeline(device, desc, "psMain", {kNoisyFormat}, kName);
    pipelines.filter = createPipeline(device, desc, "psFilter", {kAmbientOcclusionFormat}, kFilterName);
    pipelines.halfFilter = createPipeline(device, desc, "psFilter", {kHalfFilteredFormat}, kFilterName);
    pipelines.depth =
        createPipeline(device, desc, "psDepth", {kHalfDepthFormat, kGBufferNormalFormat}, kDepthName);
    pipelines.upsample = createPipeline(device, desc, "psUpsample", {kAmbientOcclusionFormat}, kUpsampleName);
    // The pass owns them from here: on failure it destroys those that were created.
    AmbientOcclusionPass pass(device, pipelines);
    if (!pipelines.main || !pipelines.filter || !pipelines.halfFilter || !pipelines.depth ||
        !pipelines.upsample)
    {
        return std::nullopt; // createGraphicsPipeline has logged why
    }
    return pass;
}

AmbientOcclusionPass::AmbientOcclusionPass(rhi::Device& device, const Pipelines& pipelines)
    : m_device(&device), m_pipelines(pipelines)
{
}

void AmbientOcclusionPass::destroy()
{
    for (rhi::PipelineHandle* pipeline : {&m_pipelines.main, &m_pipelines.filter, &m_pipelines.halfFilter,
                                          &m_pipelines.depth, &m_pipelines.upsample})
    {
        if (*pipeline)
        {
            m_device->destroyPipeline(*pipeline);
            *pipeline = rhi::PipelineHandle{};
        }
    }
}

AmbientOcclusionPass::~AmbientOcclusionPass()
{
    destroy();
}

AmbientOcclusionPass::AmbientOcclusionPass(AmbientOcclusionPass&& other) noexcept
    : m_device(other.m_device), m_pipelines(std::exchange(other.m_pipelines, Pipelines{}))
{
}

AmbientOcclusionPass& AmbientOcclusionPass::operator=(AmbientOcclusionPass&& other) noexcept
{
    if (this != &other)
    {
        destroy();
        m_device = other.m_device;
        m_pipelines = std::exchange(other.m_pipelines, Pipelines{});
    }
    return *this;
}

GraphTexture AmbientOcclusionPass::addPasses(RenderGraph& graph, const GBufferTargets& targets,
                                             u64 frameConstants, const AmbientOcclusionSettings& settings,
                                             rhi::TextureUsage extraUsage) const
{
    KAY_ASSERT_MSG(m_pipelines.main, "AmbientOcclusionPass::addPasses on a moved-from pass");
    AmbientOcclusionPushConstants constants = constantsOf(frameConstants, settings, targets.samples);
    const platform::Extent2D size = scaledSize(targets.size, constants.scale);
    // The first pass reads a depth and normals as large as its image: at half resolution, the copies.
    const HalfTargets half = settings.halfResolution
                                 ? addDepthPass(graph, targets.depth, targets.normal, targets.samples,
                                                targets.size, frameConstants)
                                 : HalfTargets{};
    const GraphTexture depth = settings.halfResolution ? half.depth : targets.depth;
    const GraphTexture normal = settings.halfResolution ? half.normal : targets.normal;
    constants.normalSamples = settings.halfResolution ? 1 : targets.samples;
    const platform::Extent2D reserved = scaledSize(graph.reservedSize(targets.depth), constants.scale);
    const GraphTexture noisy = graph.createTexture(
        TransientTextureDesc{size.width, size.height, kNoisyFormat, rhi::TextureUsage::None,
                             "Ambient occlusion (noisy)", 1, reserved.width, reserved.height});
    // It draws every pixel: the old contents are not needed.
    graph.addPass(kName)
        .read(normal)
        .read(depth)
        .colorAttachment(noisy, rhi::LoadOp::DontCare)
        .execute(
            [device = m_device, &graph, normal, depth, constants, halfResolution = settings.halfResolution,
             pipeline = m_pipelines.main](rhi::CommandList& commands) mutable
            {
                (halfResolution ? constants.halfDepth : constants.depth) =
                    device->textureIndex(graph.texture(depth));
                constants.normal = device->textureIndex(graph.texture(normal));
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
            });
    return addFilterAndUpsample(graph, targets.depth, half.depth, targets.size, noisy, frameConstants,
                                settings, extraUsage);
}

GraphTexture AmbientOcclusionPass::addFilterPasses(RenderGraph& graph, GraphTexture depth,
                                                   GraphTexture normal, platform::Extent2D size,
                                                   GraphTexture noisy, u64 frameConstants,
                                                   const AmbientOcclusionSettings& settings,
                                                   rhi::TextureUsage extraUsage) const
{
    KAY_ASSERT_MSG(m_pipelines.main, "AmbientOcclusionPass::addFilterPasses on a moved-from pass");
    const HalfTargets half =
        settings.halfResolution ? addDepthPass(graph, depth, normal, 1, size, frameConstants) : HalfTargets{};
    return addFilterAndUpsample(graph, depth, half.depth, size, noisy, frameConstants, settings, extraUsage);
}

AmbientOcclusionPass::HalfTargets AmbientOcclusionPass::addDepthPass(RenderGraph& graph, GraphTexture depth,
                                                                     GraphTexture normal, u32 normalSamples,
                                                                     platform::Extent2D size,
                                                                     u64 frameConstants) const
{
    const platform::Extent2D halfSize = scaledSize(size, 2);
    const platform::Extent2D reserved = scaledSize(graph.reservedSize(depth), 2);
    HalfTargets half;
    half.depth = graph.createTexture(TransientTextureDesc{halfSize.width, halfSize.height, kHalfDepthFormat,
                                                          rhi::TextureUsage::None, "Ambient occlusion depth",
                                                          1, reserved.width, reserved.height});
    half.normal = graph.createTexture(
        TransientTextureDesc{halfSize.width, halfSize.height, kGBufferNormalFormat, rhi::TextureUsage::None,
                             "Ambient occlusion normal", 1, reserved.width, reserved.height});
    AmbientOcclusionPushConstants constants;
    constants.frame = frameConstants;
    constants.scale = 2;
    constants.normalSamples = normalSamples;
    graph.addPass(kDepthName)
        .read(depth)
        .read(normal)
        .colorAttachment(half.depth, rhi::LoadOp::DontCare)
        .colorAttachment(half.normal, rhi::LoadOp::DontCare)
        .execute(
            [device = m_device, &graph, depth, normal, constants,
             pipeline = m_pipelines.depth](rhi::CommandList& commands) mutable
            {
                constants.depth = device->textureIndex(graph.texture(depth));
                constants.normal = device->textureIndex(graph.texture(normal));
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
            });
    return half;
}

GraphTexture AmbientOcclusionPass::addFilterAndUpsample(RenderGraph& graph, GraphTexture depth,
                                                        GraphTexture halfDepth, platform::Extent2D size,
                                                        GraphTexture noisy, u64 frameConstants,
                                                        const AmbientOcclusionSettings& settings,
                                                        rhi::TextureUsage extraUsage) const
{
    AmbientOcclusionPushConstants constants = constantsOf(frameConstants, settings, 1);
    const platform::Extent2D reserved = graph.reservedSize(depth);
    const GraphTexture filtered =
        graph.createTexture(TransientTextureDesc{size.width, size.height, kAmbientOcclusionFormat, extraUsage,
                                                 "Ambient occlusion", 1, reserved.width, reserved.height});
    if (!settings.halfResolution)
    {
        graph.addPass(kFilterName)
            .read(depth)
            .read(noisy)
            .colorAttachment(filtered, rhi::LoadOp::DontCare)
            .execute(
                [device = m_device, &graph, depth, noisy, constants,
                 pipeline = m_pipelines.filter](rhi::CommandList& commands) mutable
                {
                    constants.depth = device->textureIndex(graph.texture(depth));
                    constants.source = device->textureIndex(graph.texture(noisy));
                    commands.bindPipeline(pipeline);
                    commands.pushConstants(constants);
                    commands.draw(3);
                });
        return filtered;
    }

    // At half resolution the filter works on the first pass's image and on the copy of the depth, as large,
    // without the exponent, which comes after the upsampling.
    const platform::Extent2D halfSize = scaledSize(size, 2);
    const GraphTexture halfFiltered = graph.createTexture(
        TransientTextureDesc{halfSize.width, halfSize.height, kHalfFilteredFormat, rhi::TextureUsage::None,
                             "Ambient occlusion (half resolution)", 1, scaledSize(reserved, 2).width,
                             scaledSize(reserved, 2).height});
    AmbientOcclusionPushConstants filterConstants = constants;
    filterConstants.intensity = 1.0f;
    graph.addPass(kFilterName)
        .read(halfDepth)
        .read(noisy)
        .colorAttachment(halfFiltered, rhi::LoadOp::DontCare)
        .execute(
            [device = m_device, &graph, halfDepth, noisy, constants = filterConstants,
             pipeline = m_pipelines.halfFilter](rhi::CommandList& commands) mutable
            {
                constants.halfDepth = device->textureIndex(graph.texture(halfDepth));
                constants.source = device->textureIndex(graph.texture(noisy));
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
            });
    graph.addPass(kUpsampleName)
        .read(depth)
        .read(halfDepth)
        .read(halfFiltered)
        .colorAttachment(filtered, rhi::LoadOp::DontCare)
        .execute(
            [device = m_device, &graph, depth, halfDepth, halfFiltered, constants,
             pipeline = m_pipelines.upsample](rhi::CommandList& commands) mutable
            {
                constants.depth = device->textureIndex(graph.texture(depth));
                constants.halfDepth = device->textureIndex(graph.texture(halfDepth));
                constants.source = device->textureIndex(graph.texture(halfFiltered));
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
            });
    return filtered;
}

} // namespace kay::render
