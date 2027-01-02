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
    pipelineDesc.fragmentEntryPoint = "psReduce";
    pipelineDesc.debugName = "Tonemap, from a larger image";
    const rhi::PipelineHandle reducePipeline = device.createGraphicsPipeline(pipelineDesc);
    rhi::BufferDesc bufferDesc;
    bufferDesc.size = sizeof(GpuExposureState);
    bufferDesc.debugName = "Exposure of 1";
    const rhi::BufferHandle unitExposure = device.createBuffer(bufferDesc);
    const GpuExposureState unit;
    if (!pipeline || !reducePipeline || !unitExposure ||
        !device.uploadBuffer(unitExposure, 0, std::as_bytes(std::span(&unit, 1))))
    {
        device.destroyPipeline(pipeline); // invalid handles are ignored
        device.destroyPipeline(reducePipeline);
        device.destroyBuffer(unitExposure);
        return std::nullopt; // the device has logged why
    }
    return TonemapPass(device, pipeline, reducePipeline, unitExposure);
}

TonemapPass::TonemapPass(rhi::Device& device, rhi::PipelineHandle pipeline,
                         rhi::PipelineHandle reducePipeline, rhi::BufferHandle unitExposure)
    : m_device(&device), m_pipeline(pipeline), m_reducePipeline(reducePipeline), m_unitExposure(unitExposure)
{
}

void TonemapPass::destroy()
{
    if (m_pipeline)
    {
        m_device->destroyPipeline(m_pipeline);
        m_device->destroyPipeline(m_reducePipeline);
        m_device->destroyBuffer(m_unitExposure);
    }
}

TonemapPass::~TonemapPass()
{
    destroy();
}

TonemapPass::TonemapPass(TonemapPass&& other) noexcept
    : m_device(other.m_device), m_pipeline(std::exchange(other.m_pipeline, rhi::PipelineHandle{})),
      m_reducePipeline(std::exchange(other.m_reducePipeline, rhi::PipelineHandle{})),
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
        m_reducePipeline = std::exchange(other.m_reducePipeline, rhi::PipelineHandle{});
        m_unitExposure = std::exchange(other.m_unitExposure, rhi::BufferHandle{});
    }
    return *this;
}

void TonemapPass::addPass(RenderGraph& graph, GraphTexture source, platform::Extent2D sourceSize,
                          GraphTexture output, platform::Extent2D outputSize, const TonemapParams& params,
                          std::string_view name) const
{
    KAY_ASSERT_MSG(m_pipeline, "TonemapPass::addPass on a moved-from pass");
    KAY_ASSERT_MSG(sourceSize.width > 0 && sourceSize.height > 0 && outputSize.width > 0 &&
                       outputSize.height > 0,
                   "TonemapPass::addPass with an empty image");
    TonemapPushConstants constants;
    constants.automaticExposure =
        params.automaticExposure != 0 ? params.automaticExposure : m_device->bufferAddress(m_unitExposure);
    constants.exposure = params.exposure;
    constants.tonemapper = gpuTonemapper(params.tonemapper);
    constants.dithering = params.dithering ? 1 : 0;
    constants.storeLuma = params.storeLuma ? 1 : 0;
    constants.sourceSize = {static_cast<f32>(sourceSize.width), static_cast<f32>(sourceSize.height)};
    constants.outputSize = {static_cast<f32>(outputSize.width), static_cast<f32>(outputSize.height)};
    const bool larger = sourceSize.width > outputSize.width || sourceSize.height > outputSize.height;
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
             pipeline = larger ? m_reducePipeline : m_pipeline](rhi::CommandList& commands) mutable
            {
                constants.sourceTexture = device->textureIndex(graph.texture(source));
                constants.sourcePart = graph.usedPart(source);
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
