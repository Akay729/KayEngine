// SPDX-License-Identifier: MIT
#include "kay/render/GBufferViewPass.h"

#include <optional>
#include <utility>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/render/ShadowPass.h"
#include "kay/rhi/CommandList.h"

namespace kay::render
{

// The shader tells the views apart by these numbers (kView* in shaders/gbuffer_view.slang).
static_assert(
    static_cast<u32>(GBufferView::Albedo) == 1 && static_cast<u32>(GBufferView::MapOcclusion) == 2 &&
        static_cast<u32>(GBufferView::AmbientOcclusion) == 3 && static_cast<u32>(GBufferView::Normal) == 4 &&
        static_cast<u32>(GBufferView::Roughness) == 5 && static_cast<u32>(GBufferView::Metallic) == 6 &&
        static_cast<u32>(GBufferView::Depth) == 7 && static_cast<u32>(GBufferView::ShadowMap) == 8 &&
        static_cast<u32>(GBufferView::Velocity) == 9 && static_cast<u32>(GBufferView::MsaaEdges) == 10 &&
        static_cast<u32>(GBufferView::LightCount) == 11,
    "must match kView* in shaders/gbuffer_view.slang");

std::optional<GBufferViewPass> GBufferViewPass::create(rhi::Device& device, const GBufferViewPassDesc& desc)
{
    rhi::GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.shader = desc.shader;
    pipelineDesc.shaderPath = desc.shaderPath;
    pipelineDesc.colorFormats = {kGBufferHdrFormat};
    pipelineDesc.cullMode = rhi::CullMode::None;
    pipelineDesc.debugName = "GBufferView";
    const rhi::PipelineHandle pipeline = device.createGraphicsPipeline(pipelineDesc);
    if (!pipeline)
    {
        return std::nullopt; // createGraphicsPipeline has logged why
    }
    return GBufferViewPass(device, pipeline);
}

GBufferViewPass::GBufferViewPass(rhi::Device& device, rhi::PipelineHandle pipeline)
    : m_device(&device), m_pipeline(pipeline)
{
}

GBufferViewPass::~GBufferViewPass()
{
    if (m_pipeline)
    {
        m_device->destroyPipeline(m_pipeline);
    }
}

GBufferViewPass::GBufferViewPass(GBufferViewPass&& other) noexcept
    : m_device(other.m_device), m_pipeline(std::exchange(other.m_pipeline, rhi::PipelineHandle{}))
{
}

GBufferViewPass& GBufferViewPass::operator=(GBufferViewPass&& other) noexcept
{
    if (this != &other)
    {
        if (m_pipeline)
        {
            m_device->destroyPipeline(m_pipeline);
        }
        m_device = other.m_device;
        m_pipeline = std::exchange(other.m_pipeline, rhi::PipelineHandle{});
    }
    return *this;
}

GraphTexture GBufferViewPass::addPass(RenderGraph& graph, const GBufferTargets& targets, u64 frameConstants,
                                      const GBufferViewParams& params) const
{
    KAY_ASSERT_MSG(m_pipeline, "GBufferViewPass::addPass on a moved-from pass");
    KAY_ASSERT_MSG(params.view != GBufferView::Final && params.view != GBufferView::LightmapUv,
                   "GBufferViewPass shows a target, not the final image or what LightmapViewPass draws");
    const platform::Extent2D reserved = graph.reservedSize(targets.depth);
    const GraphTexture image = graph.createTexture(
        TransientTextureDesc{targets.size.width, targets.size.height, kGBufferHdrFormat, params.extraUsage,
                             "GBuffer view", 1, reserved.width, reserved.height});
    GBufferViewPushConstants constants;
    constants.frame = frameConstants;
    constants.view = static_cast<u32>(params.view);
    constants.depthRange = params.depthRange;
    constants.shadowNearPlane = kShadowNearPlane;
    constants.samples = targets.samples;
    if (params.clusters)
    {
        constants.clusters = params.clusters->address;
        constants.clusterMaxLights = params.clusters->maxLights;
    }
    constants.lightCount = params.lightCount;
    PassBuilder pass = graph.addPass(kName);
    pass.read(targets.albedo).read(targets.normal).read(targets.material).read(targets.depth);
    if (params.ambientOcclusion)
    {
        pass.read(params.ambientOcclusion);
    }
    if (params.shadowMap)
    {
        pass.read(params.shadowMap);
    }
    if (targets.velocity)
    {
        pass.read(targets.velocity);
    }
    if (targets.indirect)
    {
        pass.read(targets.indirect);
    }
    if (targets.samples > 1)
    {
        pass.read(targets.multisampledDepth); // for the view "MSAA edges"
    }
    // Every pixel is drawn: the old contents are not needed.
    pass.colorAttachment(image, rhi::LoadOp::DontCare)
        .execute(
            [device = m_device, &graph, targets, ambientOcclusion = params.ambientOcclusion,
             shadowMap = params.shadowMap, constants,
             pipeline = m_pipeline](rhi::CommandList& commands) mutable
            {
                constants.albedo = device->textureIndex(graph.texture(targets.albedo));
                constants.normal = device->textureIndex(graph.texture(targets.normal));
                constants.material = device->textureIndex(graph.texture(targets.material));
                constants.depth = device->textureIndex(graph.texture(targets.depth));
                if (ambientOcclusion)
                {
                    constants.ambientOcclusion = device->textureIndex(graph.texture(ambientOcclusion));
                }
                if (shadowMap)
                {
                    constants.shadowMap = device->textureIndex(graph.texture(shadowMap));
                }
                if (targets.velocity)
                {
                    constants.velocity = device->textureIndex(graph.texture(targets.velocity));
                }
                if (targets.indirect)
                {
                    constants.indirect = device->textureIndex(graph.texture(targets.indirect));
                }
                if (targets.samples > 1)
                {
                    constants.multisampledDepth =
                        device->textureIndex(graph.texture(targets.multisampledDepth));
                }
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
            });
    return image;
}

} // namespace kay::render
