// SPDX-License-Identifier: MIT
#include "kay/render/LightmapViewPass.h"

#include <array>
#include <format>
#include <limits>
#include <utility>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/core/Memory.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderView.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Pipeline.h"

namespace kay::render
{

struct LightmapViewPass::Impl
{
    rhi::Device* device = nullptr;
    std::array<rhi::PipelineHandle, kPartVariantCount> pipelines{}; // by the number of the PartVariant
    VisibleParts visible; // what the last addPass draws, which the graph reads when it executes

    void destroy()
    {
        for (const rhi::PipelineHandle pipeline : pipelines)
        {
            device->destroyPipeline(pipeline);
        }
    }

    void record(rhi::CommandList& commands, const FrameGeometry& geometry, const RenderView& view,
                const GpuAssets& assets, const math::Mat4& clipFromWorld) const;
};

std::optional<LightmapViewPass> LightmapViewPass::create(rhi::Device& device,
                                                         const LightmapViewPassDesc& desc)
{
    auto impl = std::make_unique<Impl>();
    impl->device = &device;
    for (u32 index = 0; index < kPartVariantCount; ++index)
    {
        const PartVariant variant = PartVariant::fromIndex(index);
        rhi::GraphicsPipelineDesc pipelineDesc;
        pipelineDesc.shader = desc.shader;
        pipelineDesc.shaderPath = desc.shaderPath;
        pipelineDesc.fragmentEntryPoint = variant.masked ? "psMasked" : "psMain";
        pipelineDesc.colorFormats = {kGBufferHdrFormat};
        pipelineDesc.depthFormat = rhi::Format::D32Float;
        pipelineDesc.depthTest = true;
        pipelineDesc.depthWrite = true;
        pipelineDesc.cullMode = variant.cullMode;
        pipelineDesc.debugName = std::format("LightmapView {}", index);
        impl->pipelines[index] = device.createGraphicsPipeline(pipelineDesc);
        if (!impl->pipelines[index])
        {
            impl->destroy();
            return std::nullopt; // createGraphicsPipeline has logged why
        }
    }
    return LightmapViewPass(std::move(impl));
}

LightmapViewPass::LightmapViewPass(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

LightmapViewPass::~LightmapViewPass()
{
    if (m_impl != nullptr)
    {
        m_impl->destroy();
    }
}

LightmapViewPass::LightmapViewPass(LightmapViewPass&& other) noexcept = default;

LightmapViewPass& LightmapViewPass::operator=(LightmapViewPass&& other) noexcept
{
    if (this != &other)
    {
        if (m_impl != nullptr)
        {
            m_impl->destroy();
        }
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

void LightmapViewPass::Impl::record(rhi::CommandList& commands, const FrameGeometry& geometry,
                                    const RenderView& view, const GpuAssets& assets,
                                    const math::Mat4& clipFromWorld) const
{
    LightmapViewPushConstants constants;
    constants.clipFromWorld = clipFromWorld;
    constants.instances = geometry.instanceData();
    constants.materials = device->bufferAddress(assets.materialBuffer());
    u32 boundVariant = kPartVariantCount;
    u32 boundMesh = std::numeric_limits<u32>::max();
    for (const VisiblePart& drawn : visible.parts)
    {
        const FramePart& part = geometry.parts()[drawn.part];
        if (part.variant != boundVariant)
        {
            commands.bindPipeline(pipelines[part.variant]);
            boundVariant = part.variant;
        }
        const GpuMesh& mesh = assets.mesh(part.mesh);
        if (part.mesh != boundMesh)
        {
            commands.bindIndexBuffer(mesh.indices, rhi::IndexType::U32);
            constants.vertices = device->bufferAddress(mesh.vertices);
            // Without a layout the shader does not use them, but llvmpipe reads the address all the same: it
            // must be a valid one.
            constants.lightmapUvs =
                device->bufferAddress(mesh.lightmapUvs ? mesh.lightmapUvs : mesh.vertices);
            constants.lightmapWidth = mesh.lightmapWidth;
            constants.lightmapHeight = mesh.lightmapHeight;
            boundMesh = part.mesh;
        }
        constants.instance = part.instance;
        constants.material = mesh.parts[part.part].material;
        constants.number = view.instances[part.instance].id;
        commands.pushConstants(constants);
        commands.drawIndexed(drawn.indexCount, 1, drawn.firstIndex);
    }
}

GraphTexture LightmapViewPass::addPass(RenderGraph& graph, const FrameGeometry& geometry,
                                       const RenderView& view, const GpuAssets& assets,
                                       const LightmapViewParams& params)
{
    KAY_ASSERT_MSG(m_impl != nullptr, "LightmapViewPass::addPass on a moved-from pass");
    Impl& impl = *m_impl;
    impl.visible.parts.clear();
    if (params.drawInstances)
    {
        geometry.partsInside(assets, params.frustum, params.detail, impl.visible, PartGroup::Opaque);
    }
    const GraphTexture image = graph.createTexture(
        TransientTextureDesc{params.size.width, params.size.height, kGBufferHdrFormat, params.extraUsage,
                             "Lightmap view", 1, params.reserved.width, params.reserved.height});
    const GraphTexture depth = graph.createTexture(TransientTextureDesc{
        params.size.width, params.size.height, rhi::Format::D32Float, rhi::TextureUsage::None,
        "Lightmap view, depth", 1, params.reserved.width, params.reserved.height});
    PassBuilder pass = graph.addPass(kName);
    pass.colorAttachment(image, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 1.0f})
        .depthAttachment(depth, rhi::LoadOp::Clear);
    if (!impl.visible.parts.empty())
    {
        pass.execute([&impl, &geometry, &view, &assets,
                      clipFromWorld = params.clipFromWorld](rhi::CommandList& commands)
                     { impl.record(commands, geometry, view, assets, clipFromWorld); });
    }
    return image;
}

u64 LightmapViewPass::systemMemoryBytes() const
{
    KAY_ASSERT(m_impl != nullptr);
    return heapBytes(m_impl->visible.parts);
}

} // namespace kay::render
