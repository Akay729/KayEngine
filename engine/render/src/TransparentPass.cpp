// SPDX-License-Identifier: MIT
#include "kay/render/TransparentPass.h"

#include <algorithm>
#include <array>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "GpuTypes.h"
#include "SceneLights.h"
#include "kay/core/Assert.h"
#include "kay/core/Memory.h"
#include "kay/core/Profile.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Pipeline.h"

namespace kay::render
{
namespace
{

// The faces a draw leaves out: each draw shows one side of its part.
constexpr std::array<rhi::CullMode, 2> kCullModes = {rhi::CullMode::Back, rhi::CullMode::Front};

// Into kCullModes and into the pipelines.
[[nodiscard]] usize cullIndex(rhi::CullMode cullMode)
{
    return cullMode == rhi::CullMode::Front ? 1 : 0;
}

struct Draw
{
    u32 part = 0; // into FrameGeometry::parts
    u32 firstIndex = 0;
    u32 indexCount = 0;
    rhi::CullMode cullMode = rhi::CullMode::Back;
};

} // namespace

struct TransparentPass::Impl
{
    rhi::Device* device = nullptr;
    // By cullIndex: the image alone, and with the mask for the TAA.
    std::array<rhi::PipelineHandle, kCullModes.size()> pipelines{};
    std::array<rhi::PipelineHandle, kCullModes.size()> reactivePipelines{};
    // About the last addPass.
    VisibleParts visible;
    std::vector<Draw> draws; // from the farthest; the pass function records them
    u64 triangleCount = 0;

    // Fills `draws` with those of the visible parts, from the farthest to the nearest.
    void sortDraws(std::span<const FramePart> parts)
    {
        // The parts of a mesh are as far as each other: the number, which comes last, keeps them in the order
        // of the file. std::stable_sort would do the same with memory it allocates at every frame.
        std::sort(visible.parts.begin(), visible.parts.end(),
                  [parts](const VisiblePart& a, const VisiblePart& b)
                  {
                      const f32 first = parts[a.part].cameraDistance;
                      const f32 second = parts[b.part].cameraDistance;
                      return first != second ? first > second : a.part < b.part;
                  });
        for (const VisiblePart& part : visible.parts)
        {
            const FramePart& source = parts[part.part];
            const rhi::CullMode cullMode = PartVariant::fromIndex(source.variant).cullMode;
            Draw draw{part.part, part.firstIndex, part.indexCount, cullMode};
            if (cullMode == rhi::CullMode::None)
            {
                // What the camera sees through the front faces first. A mirrored mesh has them turned.
                draw.cullMode = source.mirrored ? rhi::CullMode::Back : rhi::CullMode::Front;
                draws.push_back(draw);
                draw.cullMode = source.mirrored ? rhi::CullMode::Front : rhi::CullMode::Back;
            }
            draws.push_back(draw);
        }
        for (const Draw& draw : draws)
        {
            triangleCount += draw.indexCount / 3;
        }
    }

    void destroy()
    {
        for (auto* group : {&pipelines, &reactivePipelines})
        {
            for (rhi::PipelineHandle& pipeline : *group)
            {
                device->destroyPipeline(pipeline); // invalid handles are ignored
                pipeline = {};
            }
        }
    }
};

std::optional<TransparentPass> TransparentPass::create(rhi::Device& device, const TransparentPassDesc& desc)
{
    auto impl = std::make_unique<Impl>();
    impl->device = &device;
    for (const bool reactive : {false, true})
    {
        for (const rhi::CullMode cullMode : kCullModes)
        {
            rhi::GraphicsPipelineDesc pipelineDesc;
            pipelineDesc.shader = desc.shader;
            pipelineDesc.shaderPath = desc.shaderPath;
            pipelineDesc.vertexShader = desc.vertexShader;
            pipelineDesc.vertexShaderPath = desc.vertexShaderPath;
            pipelineDesc.fragmentEntryPoint = reactive ? "psMainReactive" : "psMain";
            pipelineDesc.colorFormats = {kGBufferHdrFormat};
            if (reactive)
            {
                pipelineDesc.colorFormats.push_back(kReactiveFormat);
            }
            pipelineDesc.depthFormat = kGBufferDepthFormat;
            pipelineDesc.depthTest = true;
            pipelineDesc.depthWrite = false;
            pipelineDesc.cullMode = cullMode;
            pipelineDesc.blend = rhi::BlendMode::Premultiplied;
            pipelineDesc.debugName =
                std::format("Transparent, cull {}{}", cullMode == rhi::CullMode::Back ? "back" : "front",
                            reactive ? ", mask" : "");
            rhi::PipelineHandle& pipeline =
                (reactive ? impl->reactivePipelines : impl->pipelines)[cullIndex(cullMode)];
            pipeline = device.createGraphicsPipeline(pipelineDesc);
            if (!pipeline)
            {
                impl->destroy();
                return std::nullopt; // createGraphicsPipeline has logged why
            }
        }
    }
    return TransparentPass(std::move(impl));
}

TransparentPass::TransparentPass(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

TransparentPass::~TransparentPass()
{
    if (m_impl != nullptr)
    {
        m_impl->destroy();
    }
}

TransparentPass::TransparentPass(TransparentPass&& other) noexcept = default;

TransparentPass& TransparentPass::operator=(TransparentPass&& other) noexcept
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

GraphTexture TransparentPass::addPass(RenderGraph& graph, const GBufferTargets& targets, u64 frameConstants,
                                      const FrameGeometry& geometry, const GpuAssets& assets,
                                      const TransparentPassParams& params)
{
    KAY_PROFILE_ZONE("Transparent parts");
    KAY_ASSERT_MSG(m_impl != nullptr, "TransparentPass::addPass on a moved-from pass");
    Impl& impl = *m_impl;
    impl.draws.clear();
    impl.triangleCount = 0;
    geometry.partsInside(assets, params.frustum, params.detail, impl.visible, PartGroup::Transparent);
    if (impl.visible.parts.empty())
    {
        return {};
    }
    const std::span<const FramePart> parts = geometry.parts();
    impl.sortDraws(parts);

    // With everything still, the history of the TAA is right as it is, and the mask would only take away some
    // of its antialiasing.
    const bool reactive =
        params.taa &&
        (params.cameraMoved || std::ranges::any_of(impl.visible.parts, [parts](const VisiblePart& visible)
                                                   { return parts[visible.part].moving; }));
    PassBuilder pass = graph.addPass(kName);
    pass.colorAttachment(targets.hdr, rhi::LoadOp::Load).depthAttachment(targets.depth, rhi::LoadOp::Load);
    GraphTexture mask;
    if (reactive)
    {
        mask =
            graph.createTexture(TransientTextureDesc{targets.size.width, targets.size.height, kReactiveFormat,
                                                     rhi::TextureUsage::None, "Reactive mask", 1});
        pass.colorAttachment(mask, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f});
    }
    ForwardPushConstants shared;
    shared.draw.frame = frameConstants;
    shared.draw.instances = geometry.instanceData();
    shared.draw.materials = impl.device->bufferAddress(assets.materialBuffer());
    shared.draw.emissiveScale = params.emissiveScale;
    shared.ambientLights = geometry.ambientLightData();
    if (params.lights)
    {
        shared.lights = gpuSceneLights(*params.lights);
        if (params.lights->shadowLight)
        {
            pass.read(params.lights->shadowMap);
        }
    }
    else
    {
        // With no lights the shader reads none; but llvmpipe reads the first one also when the loop over them
        // makes no turn, and crashed on the address 0. Any memory that exists will do.
        shared.lights.lights = frameConstants;
        shared.lights.shadow = frameConstants;
        shared.lights.directionalLights = frameConstants;
    }
    // Turned off, "Lighting" leaves what reflects light black: the transparent surfaces too.
    const bool lit = params.lights.has_value();
    pass.executeDraws(
        static_cast<u32>(impl.draws.size()),
        [&impl, &geometry, &assets, shared, reactive, lit](rhi::CommandList& commands, u32 begin, u32 end)
        {
            ForwardPushConstants constants = shared; // every part of the draws changes its own
            const auto& pipelines = reactive ? impl.reactivePipelines : impl.pipelines;
            const std::span<const FramePart> frameParts = geometry.parts();
            rhi::PipelineHandle bound;
            u32 boundMesh = std::numeric_limits<u32>::max();
            for (const Draw& draw : std::span(impl.draws).subspan(begin, end - begin))
            {
                const FramePart& part = frameParts[draw.part];
                const rhi::PipelineHandle pipeline = pipelines[cullIndex(draw.cullMode)];
                if (pipeline != bound)
                {
                    commands.bindPipeline(pipeline);
                    bound = pipeline;
                }
                const GpuMesh& mesh = assets.mesh(part.mesh);
                if (part.mesh != boundMesh)
                {
                    commands.bindIndexBuffer(mesh.indices, rhi::IndexType::U32);
                    constants.draw.vertices = impl.device->bufferAddress(mesh.vertices);
                    boundMesh = part.mesh;
                }
                constants.draw.instance = part.instance;
                constants.draw.material = mesh.parts[part.part].material;
                constants.draw.flags = part.mirrored ? kInstanceMirrored : 0u;
                constants.ambientLight = lit ? part.ambientLight : 0;
                commands.pushConstants(constants);
                commands.drawIndexed(draw.indexCount, 1, draw.firstIndex);
            }
        });
    return mask;
}

u32 TransparentPass::drawCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return static_cast<u32>(m_impl->draws.size());
}

u32 TransparentPass::culledCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->visible.culledCount;
}

u64 TransparentPass::triangleCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->triangleCount;
}

u64 TransparentPass::systemMemoryBytes() const
{
    KAY_ASSERT(m_impl != nullptr);
    return heapBytes(m_impl->visible.parts) + heapBytes(m_impl->draws);
}

} // namespace kay::render
