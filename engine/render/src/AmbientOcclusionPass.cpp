// SPDX-License-Identifier: MIT
#include "kay/render/AmbientOcclusionPass.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/rhi/CommandList.h"

namespace kay::render
{
namespace
{

// The image between the two passes: the ambient occlusion with the noise of its pattern, and the depth of the
// pixels it was computed for, which the filter reads together.
constexpr rhi::Format kNoisyFormat = rhi::Format::Rg16Float;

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

} // namespace

std::optional<AmbientOcclusionPass> AmbientOcclusionPass::create(rhi::Device& device,
                                                                 const AmbientOcclusionPassDesc& desc)
{
    rhi::GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.shader = desc.shader;
    pipelineDesc.shaderPath = desc.shaderPath;
    pipelineDesc.colorFormats = {kNoisyFormat};
    pipelineDesc.cullMode = rhi::CullMode::None;
    pipelineDesc.debugName = kName;
    const rhi::PipelineHandle pipeline = device.createGraphicsPipeline(pipelineDesc);
    if (!pipeline)
    {
        return std::nullopt; // createGraphicsPipeline has logged why
    }
    pipelineDesc.fragmentEntryPoint = "psFilter";
    pipelineDesc.colorFormats = {kAmbientOcclusionFormat};
    pipelineDesc.debugName = kFilterName;
    const rhi::PipelineHandle filterPipeline = device.createGraphicsPipeline(pipelineDesc);
    if (!filterPipeline)
    {
        device.destroyPipeline(pipeline);
        return std::nullopt;
    }
    return AmbientOcclusionPass(device, pipeline, filterPipeline);
}

AmbientOcclusionPass::AmbientOcclusionPass(rhi::Device& device, rhi::PipelineHandle pipeline,
                                           rhi::PipelineHandle filterPipeline)
    : m_device(&device), m_pipeline(pipeline), m_filterPipeline(filterPipeline)
{
}

void AmbientOcclusionPass::destroy()
{
    if (m_pipeline)
    {
        m_device->destroyPipeline(m_pipeline);
        m_device->destroyPipeline(m_filterPipeline);
    }
}

AmbientOcclusionPass::~AmbientOcclusionPass()
{
    destroy();
}

AmbientOcclusionPass::AmbientOcclusionPass(AmbientOcclusionPass&& other) noexcept
    : m_device(other.m_device), m_pipeline(std::exchange(other.m_pipeline, rhi::PipelineHandle{})),
      m_filterPipeline(std::exchange(other.m_filterPipeline, rhi::PipelineHandle{}))
{
}

AmbientOcclusionPass& AmbientOcclusionPass::operator=(AmbientOcclusionPass&& other) noexcept
{
    if (this != &other)
    {
        destroy();
        m_device = other.m_device;
        m_pipeline = std::exchange(other.m_pipeline, rhi::PipelineHandle{});
        m_filterPipeline = std::exchange(other.m_filterPipeline, rhi::PipelineHandle{});
    }
    return *this;
}

GraphTexture AmbientOcclusionPass::addPasses(RenderGraph& graph, const GBufferTargets& targets,
                                             u64 frameConstants, const AmbientOcclusionSettings& settings,
                                             rhi::TextureUsage extraUsage) const
{
    KAY_ASSERT_MSG(m_pipeline, "AmbientOcclusionPass::addPasses on a moved-from pass");
    const Samples samples = samplesOf(settings.quality);
    AmbientOcclusionPushConstants constants;
    constants.frame = frameConstants;
    constants.scale = settings.halfResolution ? 2 : 1;
    constants.sliceCount = samples.slices;
    constants.stepCount = samples.steps;
    constants.radius = std::clamp(settings.radius, AmbientOcclusionSettings::kMinRadius,
                                  AmbientOcclusionSettings::kMaxRadius);
    constants.intensity = std::clamp(settings.intensity, 0.0f, AmbientOcclusionSettings::kMaxIntensity);
    constants.normalSamples = targets.samples;

    // One pixel for each block of scale x scale pixels of the G-buffer, also where the block is cut by the
    // edge of the image.
    const u32 width = (targets.size.width + constants.scale - 1) / constants.scale;
    const u32 height = (targets.size.height + constants.scale - 1) / constants.scale;
    const GraphTexture noisy = graph.createTexture(TransientTextureDesc{
        width, height, kNoisyFormat, rhi::TextureUsage::None, "Ambient occlusion (noisy)", 1});
    const GraphTexture filtered = graph.createTexture(
        TransientTextureDesc{targets.size.width, targets.size.height, kAmbientOcclusionFormat, extraUsage,
                             "Ambient occlusion", 1});

    // Both draw every pixel: the old contents are not needed.
    graph.addPass(kName)
        .read(targets.normal)
        .read(targets.depth)
        .colorAttachment(noisy, rhi::LoadOp::DontCare)
        .execute(
            [device = m_device, &graph, targets, constants,
             pipeline = m_pipeline](rhi::CommandList& commands) mutable
            {
                constants.depth = device->textureIndex(graph.texture(targets.depth));
                constants.normal = device->textureIndex(graph.texture(targets.normal));
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
            });
    graph.addPass(kFilterName)
        .read(targets.depth)
        .read(noisy)
        .colorAttachment(filtered, rhi::LoadOp::DontCare)
        .execute(
            [device = m_device, &graph, depth = targets.depth, noisy, constants,
             pipeline = m_filterPipeline](rhi::CommandList& commands) mutable
            {
                constants.depth = device->textureIndex(graph.texture(depth));
                constants.source = device->textureIndex(graph.texture(noisy));
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
            });
    return filtered;
}

} // namespace kay::render
