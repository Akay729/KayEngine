// SPDX-License-Identifier: MIT
#include "kay/render/PickingPass.h"

#include <array>
#include <cstring>
#include <format>
#include <limits>
#include <utility>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/math/Bounds.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderView.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Pipeline.h"
#include "kay/rhi/Texture.h"

namespace kay::render
{

math::Mat4 pixelProjection(const math::Mat4& clipFromWorld, const math::Vec2& pixel, platform::Extent2D size)
{
    const auto width = static_cast<f32>(size.width);
    const auto height = static_cast<f32>(size.height);
    // The point in normalized device coordinates, Y up, goes to the middle, and a pixel fills the image.
    const f32 x = 2.0f * pixel.x / width - 1.0f;
    const f32 y = 1.0f - 2.0f * pixel.y / height;
    math::Mat4 narrow(1.0f);
    narrow[0][0] = width;
    narrow[1][1] = height;
    narrow[3][0] = -x * width;
    narrow[3][1] = -y * height;
    return narrow * clipFromWorld;
}

struct PickingPass::Impl
{
    struct Readback
    {
        rhi::BufferHandle buffer;
        // Of the frame that wrote it: the way back from the pixel to the world. nullopt: nobody has.
        std::optional<math::Mat4> worldFromPixel;
    };

    rhi::Device* device = nullptr;
    std::array<rhi::PipelineHandle, kPartVariantCount> pipelines{}; // by the number of the PartVariant
    rhi::PipelineHandle readPipeline;
    std::array<Readback, rhi::kFramesInFlight> readbacks{};
    u32 slot = 0; // of readbacks, for this frame
    std::optional<PickResult> result;
    // Of the last addPasses: what it draws, which the graph reads when it executes.
    VisibleParts opaque;
    VisibleParts transparent;

    void destroy()
    {
        for (const rhi::PipelineHandle pipeline : pipelines)
        {
            device->destroyPipeline(pipeline);
        }
        device->destroyPipeline(readPipeline);
        for (const Readback& readback : readbacks)
        {
            device->destroyBuffer(readback.buffer);
        }
    }

    void record(rhi::CommandList& commands, const FrameGeometry& geometry, const RenderView& view,
                const GpuAssets& assets, const math::Mat4& clipFromWorld) const;
};

std::optional<PickingPass> PickingPass::create(rhi::Device& device, const PickingPassDesc& desc)
{
    auto impl = std::make_unique<Impl>();
    impl->device = &device;
    bool complete = true;
    for (u32 index = 0; index < kPartVariantCount; ++index)
    {
        const PartVariant variant = PartVariant::fromIndex(index);
        rhi::GraphicsPipelineDesc pipelineDesc;
        pipelineDesc.shader = desc.shader;
        pipelineDesc.shaderPath = desc.shaderPath;
        pipelineDesc.fragmentEntryPoint = variant.masked ? "psMasked" : "psMain";
        pipelineDesc.colorFormats = {rhi::Format::R32Float};
        pipelineDesc.depthFormat = rhi::Format::D32Float;
        pipelineDesc.depthTest = true;
        pipelineDesc.depthWrite = true;
        pipelineDesc.cullMode = variant.cullMode;
        pipelineDesc.debugName = std::format("Picking {}", index);
        impl->pipelines[index] = device.createGraphicsPipeline(pipelineDesc);
        complete = complete && impl->pipelines[index];
    }
    rhi::ComputePipelineDesc readDesc;
    readDesc.shader = desc.shader;
    readDesc.shaderPath = desc.shaderPath;
    readDesc.entryPoint = "csRead";
    readDesc.debugName = "Picking, read";
    impl->readPipeline = device.createComputePipeline(readDesc);
    complete = complete && impl->readPipeline;
    for (Impl::Readback& readback : impl->readbacks)
    {
        rhi::BufferDesc bufferDesc;
        bufferDesc.size = sizeof(math::Vec2);
        bufferDesc.memory = rhi::MemoryType::Readback;
        bufferDesc.debugName = "Picking, for the CPU";
        readback.buffer = device.createBuffer(bufferDesc);
        complete = complete && readback.buffer;
    }
    if (!complete)
    {
        impl->destroy();
        return std::nullopt; // the device has logged why
    }
    return PickingPass(std::move(impl));
}

PickingPass::PickingPass(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

PickingPass::~PickingPass()
{
    if (m_impl != nullptr)
    {
        m_impl->destroy();
    }
}

PickingPass::PickingPass(PickingPass&& other) noexcept = default;

PickingPass& PickingPass::operator=(PickingPass&& other) noexcept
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

void PickingPass::beginFrame()
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    impl.slot = (impl.slot + 1) % rhi::kFramesInFlight;
    Impl::Readback& readback = impl.readbacks[impl.slot];
    if (!readback.worldFromPixel)
    {
        return;
    }
    math::Vec2 found;
    std::memcpy(&found, impl.device->mappedMemory(readback.buffer).data(), sizeof(found));
    PickResult result;
    if (found.x >= 1.0f)
    {
        result.id = static_cast<u32>(found.x) - 1;
        const math::Vec4 position = *readback.worldFromPixel * math::Vec4(0.0f, 0.0f, found.y, 1.0f);
        result.position = math::Vec3(position) / position.w;
    }
    impl.result = result;
    readback.worldFromPixel.reset();
}

void PickingPass::Impl::record(rhi::CommandList& commands, const FrameGeometry& geometry,
                               const RenderView& view, const GpuAssets& assets,
                               const math::Mat4& clipFromWorld) const
{
    PickingPushConstants constants;
    constants.clipFromWorld = clipFromWorld;
    constants.instances = geometry.instanceData();
    constants.materials = device->bufferAddress(assets.materialBuffer());
    u32 boundVariant = kPartVariantCount;
    u32 boundMesh = std::numeric_limits<u32>::max();
    for (const VisibleParts* const group : {&opaque, &transparent})
    {
        for (const VisiblePart& visible : group->parts)
        {
            const FramePart& part = geometry.parts()[visible.part];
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
                boundMesh = part.mesh;
            }
            constants.instance = part.instance;
            constants.material = mesh.parts[part.part].material;
            constants.number = view.instances[part.instance].id + 1;
            constants.transparent = part.transparent ? 1 : 0;
            commands.pushConstants(constants);
            commands.drawIndexed(visible.indexCount, 1, visible.firstIndex);
        }
    }
}

void PickingPass::addPasses(RenderGraph& graph, const FrameGeometry& geometry, const RenderView& view,
                            const GpuAssets& assets, const math::Mat4& clipFromWorld, const math::Vec2& pixel,
                            platform::Extent2D size, const std::optional<DetailView>& detail)
{
    KAY_ASSERT_MSG(m_impl != nullptr, "PickingPass::addPasses on a moved-from pass");
    Impl& impl = *m_impl;
    const math::Mat4 narrow = pixelProjection(clipFromWorld, pixel, size);
    const math::Frustum frustum = math::Frustum::fromViewProjection(narrow);
    geometry.partsInside(assets, frustum, detail, impl.opaque, PartGroup::Opaque);
    geometry.partsInside(assets, frustum, detail, impl.transparent, PartGroup::Transparent);

    const GraphTexture numbers = graph.createTexture(
        TransientTextureDesc{1, 1, rhi::Format::R32Float, rhi::TextureUsage::None, "Picking, numbers", 1});
    const GraphTexture depth = graph.createTexture(
        TransientTextureDesc{1, 1, rhi::Format::D32Float, rhi::TextureUsage::None, "Picking, depth", 1});
    PassBuilder pass = graph.addPass(kName);
    pass.colorAttachment(numbers, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f})
        .depthAttachment(depth, rhi::LoadOp::Clear);
    if (!impl.opaque.parts.empty() || !impl.transparent.parts.empty())
    {
        pass.execute([&impl, &geometry, &view, &assets, narrow](rhi::CommandList& commands)
                     { impl.record(commands, geometry, view, assets, narrow); });
    }

    Impl::Readback& readback = impl.readbacks[impl.slot];
    readback.worldFromPixel = glm::inverse(narrow);
    graph.addPass(kReadName).read(numbers).read(depth).execute(
        [&impl, &graph, numbers, depth, buffer = readback.buffer](rhi::CommandList& commands)
        {
            PickingReadPushConstants constants;
            constants.result = impl.device->bufferAddress(buffer);
            constants.numbers = impl.device->textureIndex(graph.texture(numbers));
            constants.depth = impl.device->textureIndex(graph.texture(depth));
            commands.bindPipeline(impl.readPipeline);
            commands.pushConstants(constants);
            commands.dispatch(1);
            commands.bufferBarriers(std::array{buffer});
        });
}

std::optional<PickResult> PickingPass::takeResult()
{
    KAY_ASSERT(m_impl != nullptr);
    return std::exchange(m_impl->result, std::nullopt);
}

} // namespace kay::render
