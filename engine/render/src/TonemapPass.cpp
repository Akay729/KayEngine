// SPDX-License-Identifier: MIT
#include "kay/render/TonemapPass.h"

#include <algorithm>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/rhi/CommandList.h"

namespace kay::render
{
namespace
{

// The value of Tonemapper in shaders/common/tonemap.slang.
[[nodiscard]] u32 gpuTonemapper(Tonemapper tonemapper)
{
    switch (tonemapper)
    {
        case Tonemapper::PbrNeutral:
            return kTonemapperPbrNeutral;
        case Tonemapper::Aces:
            return kTonemapperAces;
        case Tonemapper::None:
            return kTonemapperNone;
    }
    KAY_UNREACHABLE();
    return kTonemapperNone;
}

} // namespace

std::optional<TonemapPass> TonemapPass::create(rhi::Device& device, const TonemapPassDesc& desc)
{
    KAY_ASSERT_MSG(desc.outputFormat != rhi::Format::Undefined && !rhi::isDepthFormat(desc.outputFormat),
                   "TonemapPassDesc::outputFormat must be a color format");
    rhi::GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.shader = desc.shader;
    pipelineDesc.shaderPath = desc.shaderPath;
    pipelineDesc.colorFormats = {desc.outputFormat};
    pipelineDesc.cullMode = rhi::CullMode::None;
    pipelineDesc.debugName = kName;
    const rhi::PipelineHandle pipeline = device.createGraphicsPipeline(pipelineDesc);
    rhi::BufferDesc bufferDesc;
    bufferDesc.size = sizeof(GpuExposureState);
    bufferDesc.debugName = "Exposure of 1";
    const rhi::BufferHandle unitExposure = device.createBuffer(bufferDesc);
    const GpuExposureState unit;
    if (!pipeline || !unitExposure ||
        !device.uploadBuffer(unitExposure, 0, std::as_bytes(std::span(&unit, 1))))
    {
        device.destroyPipeline(pipeline); // invalid handles are ignored
        device.destroyBuffer(unitExposure);
        return std::nullopt; // the device has logged why
    }
    return TonemapPass(device, pipeline, unitExposure);
}

TonemapPass::TonemapPass(rhi::Device& device, rhi::PipelineHandle pipeline, rhi::BufferHandle unitExposure)
    : m_device(&device), m_pipeline(pipeline), m_unitExposure(unitExposure)
{
}

void TonemapPass::destroy()
{
    if (m_pipeline)
    {
        m_device->destroyPipeline(m_pipeline);
        m_device->destroyBuffer(m_unitExposure);
    }
}

TonemapPass::~TonemapPass()
{
    destroy();
}

TonemapPass::TonemapPass(TonemapPass&& other) noexcept
    : m_device(other.m_device), m_pipeline(std::exchange(other.m_pipeline, rhi::PipelineHandle{})),
      m_unitExposure(std::exchange(other.m_unitExposure, rhi::BufferHandle{}))
{
}

TonemapPass& TonemapPass::operator=(TonemapPass&& other) noexcept
{
    if (this != &other)
    {
        destroy();
        m_device = other.m_device;
        m_pipeline = std::exchange(other.m_pipeline, rhi::PipelineHandle{});
        m_unitExposure = std::exchange(other.m_unitExposure, rhi::BufferHandle{});
    }
    return *this;
}

void TonemapPass::addPass(RenderGraph& graph, GraphTexture source, GraphTexture output,
                          const TonemapParams& params, std::string_view name) const
{
    KAY_ASSERT_MSG(m_pipeline, "TonemapPass::addPass on a moved-from pass");
    TonemapPushConstants constants;
    constants.automaticExposure =
        params.automaticExposure != 0 ? params.automaticExposure : m_device->bufferAddress(m_unitExposure);
    constants.exposure = params.exposure;
    constants.tonemapper = gpuTonemapper(params.tonemapper);
    constants.dithering = params.dithering ? 1 : 0;
    constants.storeLuma = params.storeLuma ? 1 : 0;
    constants.sharpness = std::clamp(params.sharpness, 0.0f, TaaSettings::kMaxSharpness);
    // Every pixel of the output is written: its old contents are not needed.
    PassBuilder pass = graph.addPass(name);
    pass.read(source);
    if (params.overlay.isValid())
    {
        pass.read(params.overlay);
    }
    pass.colorAttachment(output, rhi::LoadOp::DontCare)
        .execute(
            [device = m_device, &graph, source, overlay = params.overlay, constants,
             pipeline = m_pipeline](rhi::CommandList& commands) mutable
            {
                constants.sourceTexture = device->textureIndex(graph.texture(source));
                if (overlay.isValid())
                {
                    constants.overlayTexture = device->textureIndex(graph.texture(overlay));
                }
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
            });
}

} // namespace kay::render
