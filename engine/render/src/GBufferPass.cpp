// SPDX-License-Identifier: MIT
#include "kay/render/GBufferPass.h"

#include <algorithm>
#include <array>
#include <bit>
#include <filesystem>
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
#include "kay/core/File.h"
#include "kay/core/Memory.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Pipeline.h"

namespace kay::render
{
namespace
{

// The name of a pipeline's cull mode, for its debug name.
[[nodiscard]] std::string_view cullName(rhi::CullMode cullMode)
{
    switch (cullMode)
    {
        case rhi::CullMode::None:
            return "none";
        case rhi::CullMode::Back:
            return "back";
        case rhi::CullMode::Front:
            return "front";
    }
    KAY_UNREACHABLE();
    return {};
}

// What the pipelines do with the velocity target.
enum class VelocityMode : u8
{
    None,    // there is none
    Written, // the part writes its velocity
    Kept,    // the target is there, and the part leaves it as it is
             // (GBufferPassParams::velocityOfMovingPartsOnly)
};
constexpr usize kVelocityModeCount = 3;

// The pipelines of one sample count, by VelocityMode and by the number of the PartVariant.
using PipelineSet = std::array<std::array<rhi::PipelineHandle, kPartVariantCount>, kVelocityModeCount>;

// The sample counts of the targets, 1, 2, 4 and 8, as indices: 0 to 3.
constexpr usize kSampleCountCount = 4;

[[nodiscard]] usize sampleCountIndex(u32 samples)
{
    KAY_ASSERT_MSG(samples == 1 || samples == 2 || samples == 4 || samples == 8, "{} samples", samples);
    return static_cast<usize>(std::countr_zero(samples));
}

// The bytes of each sample of the targets that have them all, with and without velocity.
constexpr u64 kGBufferSampleBytes = 4 + 4 + 4 + 8 + 4; // albedo, normal, material, hdr, depth
constexpr u64 kVelocityBytes = 4;

} // namespace

// The pipelines without the target `indirect`, or with it.
struct ShaderPipelines
{
    // For the pipelines created after create: the SPIR-V, and the file it is read from again, so that a
    // pipeline created after F5 has the shader of the others.
    std::vector<std::byte> shader;
    std::filesystem::path shaderPath;
    // By sampleCountIndex; empty until preparePipelines.
    std::array<PipelineSet, kSampleCountCount> pipelines{};
    std::array<bool, kSampleCountCount> created{};
};

struct GBufferPass::Impl
{
    rhi::Device* device = nullptr;
    rhi::Format indirectFormat = rhi::Format::Undefined;
    std::array<ShaderPipelines, 2> shaders; // without the lightmaps, and with them
    // About the last addPass: the parts to draw, which its pass function records.
    VisibleParts visible;
    // With the velocity of the moving parts only: within each pipeline variant, the parts that move after the
    // still ones, each in the order of FrameGeometry::parts, so that a variant binds each of its two
    // pipelines once. Drawing the parts sorted by their distance from the camera was tried in M7.0 and costs
    // more where the camera turns (Docs/ottimizzazioni.md).
    void putMovingPartsLast(std::span<const FramePart> parts)
    {
        // The number of the part comes last and keeps their order: std::stable_sort would do the same with
        // memory it allocates at every frame.
        std::sort(visible.parts.begin(), visible.parts.end(),
                  [parts](const VisiblePart& a, const VisiblePart& b)
                  {
                      const FramePart& first = parts[a.part];
                      const FramePart& second = parts[b.part];
                      if (first.variant != second.variant)
                      {
                          return first.variant < second.variant;
                      }
                      if (first.moving != second.moving)
                      {
                          return second.moving;
                      }
                      return a.part < b.part;
                  });
    }

    // Creates the pipelines of `samples`; false (logged) when one cannot be created.
    bool createPipelines(u32 samples, bool lightmaps)
    {
        ShaderPipelines& source = shaders[lightmaps ? 1 : 0];
        PipelineSet& set = source.pipelines[sampleCountIndex(samples)];
        for (usize mode = 0; mode < kVelocityModeCount; ++mode)
        {
            const bool written = static_cast<VelocityMode>(mode) == VelocityMode::Written;
            const bool kept = static_cast<VelocityMode>(mode) == VelocityMode::Kept;
            for (u32 index = 0; index < kPartVariantCount; ++index)
            {
                const PartVariant variant = PartVariant::fromIndex(index);
                rhi::GraphicsPipelineDesc pipelineDesc;
                pipelineDesc.shader = source.shader;
                pipelineDesc.shaderPath = source.shaderPath;
                pipelineDesc.vertexEntryPoint = written ? "vsMainVelocity" : "vsMain";
                // With MSAA the masked materials turn their alpha into coverage instead of discarding.
                const char* masked = !variant.masked ? "" : (samples > 1 ? "MaskedCoverage" : "Masked");
                pipelineDesc.fragmentEntryPoint =
                    std::format("psMain{}{}", masked, written ? "Velocity" : "");
                pipelineDesc.colorFormats = {kGBufferAlbedoFormat, kGBufferNormalFormat,
                                             kGBufferMaterialFormat, kGBufferHdrFormat};
                if (lightmaps)
                {
                    pipelineDesc.colorFormats.push_back(indirectFormat);
                }
                if (kept)
                {
                    pipelineDesc.keptColorTargets = 1u << pipelineDesc.colorFormats.size(); // the velocity
                }
                if (written || kept)
                {
                    pipelineDesc.colorFormats.push_back(kGBufferVelocityFormat);
                }
                pipelineDesc.depthFormat = kGBufferDepthFormat;
                pipelineDesc.samples = samples;
                pipelineDesc.depthTest = true;
                pipelineDesc.depthWrite = true;
                pipelineDesc.cullMode = variant.cullMode;
                pipelineDesc.debugName = std::format(
                    "GBuffer, cull {}{}{}{}{}", cullName(variant.cullMode), variant.masked ? ", masked" : "",
                    written ? ", velocity" : (kept ? ", velocity kept" : ""), lightmaps ? ", lightmaps" : "",
                    samples > 1 ? std::format(", {} samples", samples) : std::string());
                set[mode][index] = device->createGraphicsPipeline(pipelineDesc);
                if (!set[mode][index])
                {
                    destroy(source, samples);
                    return false; // createGraphicsPipeline has logged why
                }
            }
        }
        source.created[sampleCountIndex(samples)] = true;
        return true;
    }

    void destroy(ShaderPipelines& source, u32 samples)
    {
        PipelineSet& set = source.pipelines[sampleCountIndex(samples)];
        for (const auto& group : set)
        {
            for (const rhi::PipelineHandle pipeline : group)
            {
                device->destroyPipeline(pipeline); // invalid handles are ignored
            }
        }
        set = {};
        source.created[sampleCountIndex(samples)] = false;
    }

    void destroy()
    {
        for (ShaderPipelines& source : shaders)
        {
            for (const u32 samples : {1u, 2u, 4u, 8u})
            {
                destroy(source, samples);
            }
        }
    }
};

rhi::Format gbufferIndirectFormat(const rhi::Device& device)
{
    return device.canDrawInto(rhi::Format::Rg11b10Float) ? rhi::Format::Rg11b10Float
                                                         : rhi::Format::Rgba16Float;
}

GBufferTargets createGBufferTargets(RenderGraph& graph, platform::Extent2D size, rhi::TextureUsage extraUsage,
                                    bool velocity, u32 samples, rhi::Format indirect,
                                    platform::Extent2D reserved)
{
    KAY_ASSERT_MSG(samples == 1 || samples == 2 || samples == 4 || samples == 8, "{} samples", samples);
    const auto target = [&](rhi::Format format, const char* name, u32 count)
    {
        return graph.createTexture(TransientTextureDesc{size.width, size.height, format,
                                                        count == 1 ? extraUsage : rhi::TextureUsage::None,
                                                        name, count, reserved.width, reserved.height});
    };
    const bool multisampled = samples > 1;
    GBufferTargets targets;
    targets.albedo =
        target(kGBufferAlbedoFormat, multisampled ? "GBuffer albedo (MSAA)" : "GBuffer albedo", samples);
    targets.normal =
        target(kGBufferNormalFormat, multisampled ? "GBuffer normal (MSAA)" : "GBuffer normal", samples);
    targets.material = target(kGBufferMaterialFormat,
                              multisampled ? "GBuffer material (MSAA)" : "GBuffer material", samples);
    targets.hdr = target(kGBufferHdrFormat, "HDR", 1);
    targets.depth = target(kGBufferDepthFormat, "Depth", 1);
    if (velocity)
    {
        targets.velocity =
            target(kGBufferVelocityFormat, multisampled ? "Velocity (MSAA)" : "Velocity", samples);
    }
    if (indirect != rhi::Format::Undefined)
    {
        targets.indirect = target(indirect, multisampled ? "Indirect (MSAA)" : "Indirect", samples);
    }
    if (multisampled)
    {
        targets.multisampledHdr = target(kGBufferHdrFormat, "HDR (MSAA)", samples);
        targets.multisampledDepth = target(kGBufferDepthFormat, "Depth (MSAA)", samples);
    }
    targets.size = size;
    targets.samples = samples;
    return targets;
}

u32 msaaSampleCounts(const rhi::Device& device)
{
    u32 counts = ~0u;
    for (const rhi::Format format :
         {kGBufferAlbedoFormat, kGBufferNormalFormat, kGBufferMaterialFormat, kGBufferHdrFormat,
          kGBufferDepthFormat, kGBufferVelocityFormat, gbufferIndirectFormat(device)})
    {
        counts &= device.supportedSampleCounts(format);
    }
    return counts & (1u | 2u | 4u | 8u);
}

u32 nearestSampleCount(u32 supported, u32 requested)
{
    u32 nearest = 1;
    for (const u32 count : {2u, 4u, 8u})
    {
        if ((supported & count) == 0)
        {
            continue;
        }
        const auto distance = [requested](u32 value)
        {
            return value > requested ? value - requested : requested - value;
        };
        // In increasing order, so the smaller of two equally near stays.
        if (nearest == 1 || distance(count) < distance(nearest))
        {
            nearest = count;
        }
    }
    return nearest;
}

u64 gbufferBytes(platform::Extent2D size, bool velocity, u32 samples, rhi::Format indirect)
{
    const u64 pixels = u64{size.width} * size.height;
    u64 perPixel = samples * (kGBufferSampleBytes + (velocity ? kVelocityBytes : 0) +
                              rhi::formatBytesPerPixel(indirect)); // 0 for Undefined
    if (samples > 1)
    {
        perPixel +=
            rhi::formatBytesPerPixel(kGBufferHdrFormat) + rhi::formatBytesPerPixel(kGBufferDepthFormat);
    }
    return pixels * perPixel;
}

std::optional<GBufferPass> GBufferPass::create(rhi::Device& device, const GBufferPassDesc& desc)
{
    auto impl = std::make_unique<Impl>();
    impl->device = &device;
    impl->indirectFormat = gbufferIndirectFormat(device);
    impl->shaders[0].shader.assign(desc.shader.begin(), desc.shader.end());
    impl->shaders[0].shaderPath = desc.shaderPath;
    impl->shaders[1].shader.assign(desc.lightmapShader.begin(), desc.lightmapShader.end());
    impl->shaders[1].shaderPath = desc.lightmapShaderPath;
    if (!impl->createPipelines(1, false))
    {
        return std::nullopt;
    }
    return GBufferPass(std::move(impl));
}

bool GBufferPass::preparePipelines(u32 samples, bool lightmaps)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    ShaderPipelines& source = impl.shaders[lightmaps ? 1 : 0];
    if (source.created[sampleCountIndex(samples)])
    {
        return true;
    }
    KAY_ASSERT_MSG(!source.shader.empty(),
                   "GBufferPass::preparePipelines: lightmaps need GBufferPassDesc::lightmapShader");
    // The file again, if there is one: F5 may have changed it since create.
    if (!source.shaderPath.empty())
    {
        if (std::optional<std::vector<std::byte>> current = readBinaryFile(source.shaderPath))
        {
            source.shader = std::move(*current);
        }
    }
    return impl.createPipelines(samples, lightmaps);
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

void GBufferPass::addPass(RenderGraph& graph, const GBufferTargets& targets, u64 frameConstants,
                          const FrameGeometry& geometry, const GpuAssets& assets,
                          const GBufferPassParams& params)
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    impl.visible.parts.clear();
    impl.visible.culledCount = 0;
    impl.visible.triangleCount = 0;

    std::array<f32, 4> background = params.background;
    for (f32& channel : background)
    {
        channel = std::min(channel, kMaxHdr);
    }
    // With MSAA the light and the depth go into their multisampled targets, then into hdr and depth.
    const bool multisampled = targets.samples > 1;
    const bool withLightmaps = targets.indirect.isValid();
    KAY_ASSERT_MSG(impl.shaders[withLightmaps ? 1 : 0].created[sampleCountIndex(targets.samples)],
                   "GBufferPass::addPass: call preparePipelines({}, {}) first", targets.samples,
                   withLightmaps);
    KAY_ASSERT_MSG(!withLightmaps || (params.lightmaps != nullptr && !params.lightmaps->isEmpty()),
                   "GBufferPass::addPass: the target indirect needs lightmaps");
    const GraphTexture hdr = multisampled ? targets.multisampledHdr : targets.hdr;
    const GraphTexture depth = multisampled ? targets.multisampledDepth : targets.depth;
    PassBuilder pass = graph.addPass(kName);
    pass.colorAttachment(targets.albedo, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f})
        .colorAttachment(targets.normal, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f})
        .colorAttachment(targets.material, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f})
        .colorAttachment(hdr, rhi::LoadOp::Clear, background)
        .depthAttachment(depth, rhi::LoadOp::Clear);
    if (withLightmaps)
    {
        pass.colorAttachment(targets.indirect, rhi::LoadOp::Clear, {0.0f, 0.0f, 0.0f, 0.0f});
    }
    const bool withVelocity = targets.velocity.isValid();
    const bool movingOnly = withVelocity && params.velocityOfMovingPartsOnly;
    if (withVelocity)
    {
        const f32 clear = movingOnly ? kVelocityFromDepth : 0.0f;
        pass.colorAttachment(targets.velocity, rhi::LoadOp::Clear, {clear, clear, 0.0f, 0.0f});
    }
    if (multisampled)
    {
        pass.resolve(depth, targets.depth);
        if (params.resolveHdr)
        {
            pass.resolve(hdr, targets.hdr);
        }
    }
    if (!params.drawInstances)
    {
        return; // a pass without a function only clears its targets
    }
    geometry.partsInside(assets, params.frustum, params.detail, impl.visible);
    if (impl.visible.parts.empty())
    {
        return;
    }
    if (movingOnly)
    {
        impl.putMovingPartsLast(geometry.parts());
    }

    GBufferPushConstants shared;
    shared.draw.frame = frameConstants;
    shared.draw.instances = geometry.instanceData();
    shared.draw.materials = impl.device->bufferAddress(assets.materialBuffer());
    shared.draw.emissiveScale = params.emissiveScale;
    shared.samples = targets.samples;
    if (withLightmaps)
    {
        shared.lightmapPlaces = impl.device->bufferAddress(params.lightmaps->places());
        shared.ambientLights = geometry.ambientLightData();
    }
    pass.executeDraws(
        static_cast<u32>(impl.visible.parts.size()),
        [&impl, &geometry, &assets, shared, withVelocity, movingOnly,
         withLightmaps](rhi::CommandList& commands, u32 begin, u32 end)
        {
            GBufferPushConstants constants = shared; // every part of the draws changes its own
            const PipelineSet& set =
                impl.shaders[withLightmaps ? 1 : 0].pipelines[sampleCountIndex(constants.samples)];
            const auto& none = set[static_cast<usize>(VelocityMode::None)];
            const auto& written = set[static_cast<usize>(VelocityMode::Written)];
            const auto& kept = set[static_cast<usize>(VelocityMode::Kept)];
            const std::span<const FramePart> parts = geometry.parts();
            rhi::PipelineHandle bound;
            u32 boundMesh = std::numeric_limits<u32>::max();
            for (const VisiblePart& visible : std::span(impl.visible.parts).subspan(begin, end - begin))
            {
                const FramePart& part = parts[visible.part];
                const rhi::PipelineHandle pipeline =
                    !withVelocity ? none[part.variant]
                                  : (movingOnly && !part.moving ? kept[part.variant] : written[part.variant]);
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
                    if (withLightmaps)
                    {
                        // Without a layout the shader does not use them, but llvmpipe reads the address all
                        // the same: it must be a valid one.
                        constants.lightmapUvs =
                            impl.device->bufferAddress(mesh.lightmapUvs ? mesh.lightmapUvs : mesh.vertices);
                    }
                    boundMesh = part.mesh;
                }
                constants.draw.instance = part.instance;
                constants.draw.material = mesh.parts[part.part].material;
                constants.draw.flags = part.mirrored ? kInstanceMirrored : 0u;
                constants.lightmap = part.lightmap;
                constants.ambientLight = part.ambientLight;
                commands.pushConstants(constants);
                commands.drawIndexed(visible.indexCount, 1, visible.firstIndex);
            }
        });
}

u32 GBufferPass::drawCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return static_cast<u32>(m_impl->visible.parts.size());
}

u32 GBufferPass::culledCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->visible.culledCount;
}

u64 GBufferPass::triangleCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->visible.triangleCount;
}

u64 GBufferPass::systemMemoryBytes() const
{
    KAY_ASSERT(m_impl != nullptr);
    return heapBytes(m_impl->shaders[0].shader) + heapBytes(m_impl->shaders[1].shader) +
           heapBytes(m_impl->visible.parts);
}

} // namespace kay::render
