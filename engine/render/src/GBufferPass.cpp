// SPDX-License-Identifier: MIT
#include "kay/render/GBufferPass.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/math/Math.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Pipeline.h"

namespace kay::render
{
namespace
{

// The faces each family of pipelines culls: back faces; front faces, for transforms that mirror the mesh and
// so turn its winding; none, for double-sided materials.
constexpr std::array<rhi::CullMode, 3> kCullModes = {rhi::CullMode::Back, rhi::CullMode::Front,
                                                     rhi::CullMode::None};
constexpr std::array<std::string_view, 3> kCullNames = {"back", "front", "none"};
constexpr u32 kCullBack = 0;
constexpr u32 kCullFront = 1;
constexpr u32 kCullNone = 2;
// Each family has an opaque and a masked pipeline.
constexpr u32 kVariantCount = static_cast<u32>(kCullModes.size()) * 2;

[[nodiscard]] constexpr u32 variantIndex(u32 cull, bool masked)
{
    return cull * 2 + (masked ? 1u : 0u);
}

// The frame's instance buffer starts with room for this many instances, and doubles when needed.
constexpr u64 kMinInstanceBufferSize = 64 * sizeof(GpuInstance);

// One draw call: a part of the mesh of an instance.
struct Draw
{
    u32 variant = 0;
    u32 mesh = 0;     // number in GpuAssets
    u32 part = 0;     // into the mesh's parts
    u32 instance = 0; // into the frame's instances (and RenderView::instances)
    bool mirrored = false;
};

} // namespace

struct GBufferPass::Impl
{
    struct FrameBuffer
    {
        rhi::BufferHandle buffer;
        u64 size = 0;
    };

    rhi::Device* device = nullptr;
    std::array<rhi::PipelineHandle, kVariantCount> pipelines{};
    // Each frame in flight has its instance buffer: addPass writes the one of the frame that finished
    // kFramesInFlight frames ago.
    std::array<FrameBuffer, rhi::kFramesInFlight> buffers{};
    u32 nextBuffer = 0;
    // The draws of the last addPass, recorded by its pass function.
    std::vector<Draw> draws;
    u32 skipped = 0;

    void destroy()
    {
        for (const rhi::PipelineHandle pipeline : pipelines)
        {
            device->destroyPipeline(pipeline);
        }
        for (FrameBuffer& frame : buffers)
        {
            device->destroyBuffer(frame.buffer);
            frame = FrameBuffer{};
        }
        pipelines = {};
    }
};

GBufferTargets createGBufferTargets(RenderGraph& graph, platform::Extent2D size, rhi::TextureUsage extraUsage)
{
    const auto target = [&](rhi::Format format, const char* name)
    {
        return graph.createTexture(TransientTextureDesc{size.width, size.height, format, extraUsage, name});
    };
    GBufferTargets targets;
    targets.albedo = target(kGBufferAlbedoFormat, "GBuffer albedo");
    targets.normal = target(kGBufferNormalFormat, "GBuffer normal");
    targets.material = target(kGBufferMaterialFormat, "GBuffer material");
    targets.hdr = target(kGBufferHdrFormat, "HDR");
    targets.depth = target(kGBufferDepthFormat, "Depth");
    targets.size = size;
    return targets;
}

std::optional<GBufferPass> GBufferPass::create(rhi::Device& device, const GBufferPassDesc& desc)
{
    auto impl = std::make_unique<Impl>();
    impl->device = &device;
    for (u32 cull = 0; cull < kCullModes.size(); ++cull)
    {
        for (const bool masked : {false, true})
        {
            rhi::GraphicsPipelineDesc pipelineDesc;
            pipelineDesc.shader = desc.shader;
            pipelineDesc.shaderPath = desc.shaderPath;
            pipelineDesc.fragmentEntryPoint = masked ? "psMainMasked" : "psMain";
            pipelineDesc.colorFormats = {kGBufferAlbedoFormat, kGBufferNormalFormat, kGBufferMaterialFormat,
                                         kGBufferHdrFormat};
            pipelineDesc.depthFormat = kGBufferDepthFormat;
            pipelineDesc.depthTest = true;
            pipelineDesc.depthWrite = true;
            pipelineDesc.cullMode = kCullModes[cull];
            pipelineDesc.debugName =
                std::format("GBuffer, cull {}{}", kCullNames[cull], masked ? ", masked" : "");
            const rhi::PipelineHandle pipeline = device.createGraphicsPipeline(pipelineDesc);
            if (!pipeline)
            {
                impl->destroy();
                return std::nullopt; // createGraphicsPipeline has logged why
            }
            impl->pipelines[variantIndex(cull, masked)] = pipeline;
        }
    }
    return GBufferPass(std::move(impl));
}

GBufferPass::GBufferPass(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

GBufferPass::~GBufferPass()
{
    if (m_impl != nullptr)
    {
        m_impl->destroy();
    }
}

GBufferPass::GBufferPass(GBufferPass&& other) noexcept = default;

GBufferPass& GBufferPass::operator=(GBufferPass&& other) noexcept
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

bool GBufferPass::addPass(RenderGraph& graph, const GBufferTargets& targets, u64 frameConstants,
                          const RenderView& view, const GpuAssets& assets, const GBufferPassParams& params)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    rhi::Device& device = *impl.device;
    impl.draws.clear();
    impl.skipped = 0;

    std::array<f32, 4> background = params.background;
    for (f32& channel : background)
    {
        channel = std::min(channel, kMaxHdr);
    }
    PassBuilder pass = graph.addPass(kName);
    pass.colorAttachment(targets.albedo, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f})
        .colorAttachment(targets.normal, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f})
        .colorAttachment(targets.material, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f})
        .colorAttachment(targets.hdr, rhi::LoadOp::Clear, background)
        .depthAttachment(targets.depth, rhi::LoadOp::Clear);
    if (!params.drawInstances || view.instances.empty())
    {
        return true; // a pass without a function only clears its targets
    }

    // The instances of this frame, with the matrix for their normals, into this frame's buffer.
    Impl::FrameBuffer& frame = impl.buffers[impl.nextBuffer];
    impl.nextBuffer = (impl.nextBuffer + 1) % rhi::kFramesInFlight;
    const u64 bytes = view.instances.size() * sizeof(GpuInstance);
    if (frame.size < bytes)
    {
        device.destroyBuffer(frame.buffer);
        frame = Impl::FrameBuffer{};
        rhi::BufferDesc desc;
        desc.size = std::max(kMinInstanceBufferSize, std::bit_ceil(bytes));
        desc.memory = rhi::MemoryType::Upload;
        desc.debugName = "GBuffer instances";
        frame.buffer = device.createBuffer(desc);
        if (!frame.buffer)
        {
            return false; // createBuffer has logged why
        }
        frame.size = desc.size;
    }
    const std::span<std::byte> memory = device.mappedMemory(frame.buffer);
    for (usize i = 0; i < view.instances.size(); ++i)
    {
        GpuInstance instance;
        instance.worldFromObject = view.instances[i].world;
        instance.normalFromObject = math::normalMatrix(view.instances[i].world);
        std::memcpy(memory.data() + i * sizeof(GpuInstance), &instance, sizeof(GpuInstance));
    }

    // Every part of every instance whose mesh is known, grouped by pipeline so that the pass binds each one
    // once.
    for (usize i = 0; i < view.instances.size(); ++i)
    {
        const RenderInstance& instance = view.instances[i];
        if (instance.mesh >= assets.meshCount())
        {
            ++impl.skipped;
            continue;
        }
        const GpuMesh& mesh = assets.mesh(instance.mesh);
        const bool mirrored = glm::determinant(math::Mat3(instance.world)) < 0.0f;
        for (usize part = 0; part < mesh.parts.size(); ++part)
        {
            const GpuMaterialInfo& info = assets.materialInfo(mesh.parts[part].material);
            const u32 cull = info.doubleSided ? kCullNone : (mirrored ? kCullFront : kCullBack);
            impl.draws.push_back(Draw{variantIndex(cull, info.alphaMode == assets::AlphaMode::Mask),
                                      instance.mesh, static_cast<u32>(part), static_cast<u32>(i), mirrored});
        }
    }
    if (impl.skipped > 0)
    {
        logDebug("GBuffer: {} instances name a mesh that is not on the GPU: skipped", impl.skipped);
    }
    if (impl.draws.empty())
    {
        return true;
    }
    std::stable_sort(impl.draws.begin(), impl.draws.end(),
                     [](const Draw& a, const Draw& b) { return a.variant < b.variant; });

    GBufferPushConstants constants;
    constants.frame = frameConstants;
    constants.instances = device.bufferAddress(frame.buffer);
    constants.materials = device.bufferAddress(assets.materialBuffer());
    constants.emissiveScale = params.emissiveScale;
    pass.execute(
        [&impl, &assets, constants](rhi::CommandList& commands) mutable
        {
            u32 boundVariant = kVariantCount;
            u32 boundMesh = std::numeric_limits<u32>::max();
            for (const Draw& draw : impl.draws)
            {
                if (draw.variant != boundVariant)
                {
                    commands.bindPipeline(impl.pipelines[draw.variant]);
                    boundVariant = draw.variant;
                }
                const GpuMesh& mesh = assets.mesh(draw.mesh);
                if (draw.mesh != boundMesh)
                {
                    commands.bindIndexBuffer(mesh.indices, rhi::IndexType::U32);
                    constants.vertices = impl.device->bufferAddress(mesh.vertices);
                    boundMesh = draw.mesh;
                }
                const GpuMeshPart& part = mesh.parts[draw.part];
                constants.instance = draw.instance;
                constants.material = part.material;
                constants.flags = draw.mirrored ? kInstanceMirrored : 0u;
                commands.pushConstants(constants);
                commands.drawIndexed(part.indexCount, 1, part.firstIndex);
            }
        });
    return true;
}

u32 GBufferPass::drawCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return static_cast<u32>(m_impl->draws.size());
}

u32 GBufferPass::skippedInstances() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->skipped;
}

} // namespace kay::render
