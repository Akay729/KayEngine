// SPDX-License-Identifier: MIT
#include "kay/render/FxaaPass.h"

#include <optional>
#include <utility>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/rhi/CommandList.h"

namespace kay::render
{
namespace
{

// What a quality stands for. The numbers are those that FXAA 3.11 suggests.
[[nodiscard]] FxaaPushConstants constantsOf(FxaaQuality quality)
{
    FxaaPushConstants constants;
    switch (quality)
    {
        case FxaaQuality::Low:
            constants.edgeThreshold = 0.25f;
            constants.minEdgeThreshold = 0.0833f;
            constants.subpixel = 0.5f;
            constants.quality = 0;
            return constants;
        case FxaaQuality::Medium:
            constants.edgeThreshold = 0.166f;
            constants.minEdgeThreshold = 0.0625f;
            constants.subpixel = 0.75f;
            constants.quality = 1;
            return constants;
        case FxaaQuality::High:
            constants.edgeThreshold = 0.125f;
            constants.minEdgeThreshold = 0.0312f;
            constants.subpixel = 0.75f;
            constants.quality = 2;
            return constants;
    }
    KAY_UNREACHABLE();
    return constants;
}

} // namespace

std::optional<FxaaPass> FxaaPass::create(rhi::Device& device, const FxaaPassDesc& desc)
{
    KAY_ASSERT_MSG(desc.outputFormat != rhi::Format::Undefined && !rhi::isDepthFormat(desc.outputFormat),
                   "FxaaPassDesc::outputFormat must be a color format");
    rhi::GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.shader = desc.shader;
    pipelineDesc.shaderPath = desc.shaderPath;
    pipelineDesc.colorFormats = {desc.outputFormat};
    pipelineDesc.cullMode = rhi::CullMode::None;
    pipelineDesc.debugName = kName;
    const rhi::PipelineHandle pipeline = device.createGraphicsPipeline(pipelineDesc);
    if (!pipeline)
    {
        return std::nullopt; // the device has logged why
    }
    return FxaaPass(device, pipeline);
}

void FxaaPass::destroy()
{
    if (m_pipeline)
    {
        m_device->destroyPipeline(m_pipeline);
    }
}

FxaaPass::~FxaaPass()
{
    destroy();
}

FxaaPass::FxaaPass(FxaaPass&& other) noexcept
    : m_device(other.m_device), m_pipeline(std::exchange(other.m_pipeline, rhi::PipelineHandle{}))
{
}

FxaaPass& FxaaPass::operator=(FxaaPass&& other) noexcept
{
    if (this != &other)
    {
        destroy();
        m_device = other.m_device;
        m_pipeline = std::exchange(other.m_pipeline, rhi::PipelineHandle{});
    }
    return *this;
}

void FxaaPass::addPass(RenderGraph& graph, GraphTexture source, platform::Extent2D size, GraphTexture output,
                       const FxaaSettings& settings, GraphTexture overlay, std::string_view name) const
{
    KAY_ASSERT_MSG(m_pipeline, "FxaaPass::addPass on a moved-from pass");
    KAY_ASSERT(size.width > 0 && size.height > 0);
    FxaaPushConstants constants = constantsOf(settings.quality);
    constants.texelSize = {1.0f / static_cast<f32>(size.width), 1.0f / static_cast<f32>(size.height)};
    // Every pixel of the output is written: its old contents are not needed.
    PassBuilder pass = graph.addPass(name);
    pass.read(source);
    if (overlay.isValid())
    {
        pass.read(overlay);
    }
    pass.colorAttachment(output, rhi::LoadOp::DontCare)
        .execute(
            [device = m_device, &graph, source, overlay, constants,
             pipeline = m_pipeline](rhi::CommandList& commands) mutable
            {
                constants.sourceTexture = device->textureIndex(graph.texture(source));
                if (overlay.isValid())
                {
                    constants.overlayTexture = device->textureIndex(graph.texture(overlay));
                    constants.overlayPart = graph.usedPart(overlay);
                }
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
            });
}

} // namespace kay::render
