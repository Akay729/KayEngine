// SPDX-License-Identifier: MIT
#include "kay/render/LightingPass.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <utility>

#include "GpuTypes.h"
#include "SceneLights.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/math/Bounds.h"
#include "kay/render/DfgTable.h"
#include "kay/render/GpuReflections.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Pipeline.h"

namespace kay::render
{
namespace
{

// The mask of the edges of a multisampled G-buffer: a depth target of one sample, in which the first pass of
// the MSAA writes 1 on the edges, so that the depth test lets only those through to the second.
constexpr rhi::Format kEdgeMaskFormat = rhi::Format::D32Float;

// Where the GpuLightData starts in a buffer of the lights, after kMaxLights of them, and then the numbers of
// the directional lights, as many u32 at most, and a 0 after the last one (clusterListStart in
// shaders/common/clusters.slang says why).
constexpr usize kDataOffset = LightingPass::kMaxLights * sizeof(GpuLight);
constexpr usize kDirectionalOffset = kDataOffset + sizeof(GpuLightData);
// Then the reflection probes of the frame.
constexpr usize kReflectionsOffset = kDirectionalOffset + (LightingPass::kMaxLights + 1) * sizeof(u32);
constexpr usize kReflectionsSize = GpuReflections::kMaxVisible * sizeof(GpuReflectionProbe);

// A RenderLight as shaders/common/lights.slang reads it: the range and the cones become the factors of the
// falloffs of common/brdf.slang (distanceAttenuation, spotAttenuation).
[[nodiscard]] GpuLight gpuLight(const RenderLight& light)
{
    GpuLight out;
    out.position = light.position;
    out.invRangeSquared = light.range > 0.0f ? 1.0f / (light.range * light.range) : 0.0f;
    out.direction = light.direction;
    out.intensity = light.color * light.intensity;
    switch (light.type)
    {
        case assets::LightType::Directional:
            out.type = kLightDirectional;
            break;
        case assets::LightType::Point:
            out.type = kLightPoint;
            break;
        case assets::LightType::Spot:
        {
            // KHR_lights_punctual: a smooth step between the cosines of the two cones.
            out.type = kLightSpot;
            const f32 cosOuter = std::cos(light.outerConeAngle);
            const f32 cosInner = std::cos(light.innerConeAngle);
            out.spotScale = 1.0f / std::max(cosInner - cosOuter, 0.001f);
            out.spotOffset = -cosOuter * out.spotScale;
            break;
        }
    }
    return out;
}

} // namespace

struct LightingPass::Impl
{
    rhi::Device* device = nullptr;
    rhi::PipelineHandle pipeline;
    // For a multisampled G-buffer: every pixel from its sample 0, then the edges sample by sample.
    rhi::PipelineHandle multisampledPipeline;
    rhi::PipelineHandle edgesPipeline;
    rhi::TextureHandle dfg; // the table of DfgTable.h
    // Each frame in flight has its buffer of kMaxLights lights, then the GpuLightData and the directional
    // lights: addPass writes the one of the frame that finished kFramesInFlight frames ago.
    std::array<rhi::BufferHandle, rhi::kFramesInFlight> buffers{};
    u32 nextBuffer = 0;
    u32 lightCount = 0;
    u32 reflectionCount = 0;
    // The number of lights of the last addPass's view, to warn once each time it changes beyond kMaxLights.
    usize viewLightCount = 0;

    void destroy()
    {
        device->destroyPipeline(pipeline); // invalid handles are ignored
        pipeline = {};
        device->destroyPipeline(multisampledPipeline);
        multisampledPipeline = {};
        device->destroyPipeline(edgesPipeline);
        edgesPipeline = {};
        device->destroyTexture(dfg);
        dfg = {};
        for (rhi::BufferHandle& buffer : buffers)
        {
            device->destroyBuffer(buffer);
            buffer = {};
        }
    }
};

std::optional<LightingPass> LightingPass::create(rhi::Device& device, const LightingPassDesc& desc)
{
    auto impl = std::make_unique<Impl>();
    impl->device = &device;
    rhi::GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.shader = desc.shader;
    pipelineDesc.shaderPath = desc.shaderPath;
    pipelineDesc.vertexShader = desc.vertexShader;
    pipelineDesc.vertexShaderPath = desc.vertexShaderPath;
    pipelineDesc.colorFormats = {kGBufferHdrFormat};
    pipelineDesc.cullMode = rhi::CullMode::None;
    pipelineDesc.blend = rhi::BlendMode::Additive;
    pipelineDesc.debugName = kName;
    impl->pipeline = device.createGraphicsPipeline(pipelineDesc);
    // With MSAA: hdr written whole, and the mask of the edges, written by the first pass and tested by the
    // second.
    pipelineDesc.fragmentEntryPoint = "psMainMultisampled";
    pipelineDesc.blend = rhi::BlendMode::Opaque;
    pipelineDesc.depthFormat = kEdgeMaskFormat;
    pipelineDesc.depthTest = true;
    pipelineDesc.depthCompare = rhi::CompareOp::Always;
    pipelineDesc.depthWrite = true;
    pipelineDesc.debugName = "Lighting, MSAA";
    impl->multisampledPipeline = device.createGraphicsPipeline(pipelineDesc);
    pipelineDesc.vertexEntryPoint = "vsMainEdges";
    pipelineDesc.fragmentEntryPoint = "psMainEdges";
    pipelineDesc.depthCompare = rhi::CompareOp::Less;
    pipelineDesc.depthWrite = false;
    pipelineDesc.debugName = kEdgesName;
    impl->edgesPipeline = device.createGraphicsPipeline(pipelineDesc);
    impl->dfg = createDfgTexture(device);
    if (!impl->pipeline || !impl->multisampledPipeline || !impl->edgesPipeline || !impl->dfg)
    {
        impl->destroy();
        return std::nullopt; // logged why
    }
    GpuLightData data;
    data.dfg = device.textureIndex(impl->dfg);
    for (rhi::BufferHandle& buffer : impl->buffers)
    {
        rhi::BufferDesc bufferDesc;
        bufferDesc.size = kReflectionsOffset + kReflectionsSize;
        bufferDesc.memory = rhi::MemoryType::Upload;
        bufferDesc.debugName = "Lights";
        buffer = device.createBuffer(bufferDesc);
        if (!buffer)
        {
            impl->destroy();
            return std::nullopt; // createBuffer has logged why
        }
        // llvmpipe reads the first element of a list also when the loop over it makes no turn: the numbers in
        // there must be of something that exists, not what this memory was before.
        const std::span<std::byte> memory = device.mappedMemory(buffer);
        std::ranges::fill(memory, std::byte{0});
        data.reflections = device.bufferAddress(buffer) + kReflectionsOffset;
        std::memcpy(memory.data() + kDataOffset, &data, sizeof(data));
    }
    return LightingPass(std::move(impl));
}

LightingPass::LightingPass(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

LightingPass::~LightingPass()
{
    if (m_impl != nullptr)
    {
        m_impl->destroy();
    }
}

LightingPass::LightingPass(LightingPass&& other) noexcept = default;

LightingPass& LightingPass::operator=(LightingPass&& other) noexcept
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

FrameLights LightingPass::addPass(RenderGraph& graph, const GBufferTargets& targets, u64 frameConstants,
                                  std::span<const RenderLight> lights, const LightingParams& params)
{
    KAY_ASSERT_MSG(m_impl != nullptr, "LightingPass::addPass on a moved-from pass");
    Impl& impl = *m_impl;
    if (lights.size() > kMaxLights && lights.size() != impl.viewLightCount)
    {
        logWarn("Lighting: the view has {} lights, the pass uses only the first {}", lights.size(),
                kMaxLights);
    }
    impl.viewLightCount = lights.size();
    impl.lightCount = static_cast<u32>(std::min<usize>(lights.size(), kMaxLights));

    const rhi::BufferHandle buffer = impl.buffers[impl.nextBuffer];
    impl.nextBuffer = (impl.nextBuffer + 1) % rhi::kFramesInFlight;
    const std::span<std::byte> memory = impl.device->mappedMemory(buffer);
    u32 directionalCount = 0;
    for (u32 i = 0; i < impl.lightCount; ++i)
    {
        const GpuLight light = gpuLight(lights[i]);
        std::memcpy(memory.data() + usize{i} * sizeof(GpuLight), &light, sizeof(GpuLight));
        if (light.type == kLightDirectional)
        {
            std::memcpy(memory.data() + kDirectionalOffset + usize{directionalCount} * sizeof(u32), &i,
                        sizeof(i));
            ++directionalCount;
        }
    }
    constexpr u32 kEnd = 0;
    std::memcpy(memory.data() + kDirectionalOffset + usize{directionalCount} * sizeof(u32), &kEnd,
                sizeof(kEnd));

    impl.reflectionCount =
        params.reflections == nullptr
            ? 0
            : params.reflections->writeVisible(math::Frustum::fromViewProjection(params.clipFromWorld),
                                               params.cameraPosition,
                                               memory.subspan(kReflectionsOffset, kReflectionsSize));
    std::memcpy(memory.data() + kDataOffset + offsetof(GpuLightData, reflectionCount), &impl.reflectionCount,
                sizeof(impl.reflectionCount));

    FrameLights frameLights;
    frameLights.lights = impl.device->bufferAddress(buffer);
    frameLights.data = frameLights.lights + kDataOffset;
    frameLights.directionalLights = frameLights.lights + kDirectionalOffset;
    frameLights.lightCount = impl.lightCount;
    frameLights.directionalCount = directionalCount;
    frameLights.ambientLuminance = params.ambientLuminance;
    frameLights.multipleBounces = params.multipleBounces;
    frameLights.clusters = params.clusters;
    // The shadow map's texture index is known only when the graph executes: the lambda writes it.
    std::optional<ShadowMap> shadow;
    GpuShadow gpuShadow;
    if (params.shadow && params.shadow->texture && params.shadow->light < impl.lightCount)
    {
        shadow = params.shadow;
        const f32 side = static_cast<f32>(std::max(shadow->side, 1u));
        gpuShadow.shadowFromWorld = shadow->clipFromWorld;
        gpuShadow.filter = static_cast<u32>(shadow->filter);
        // One texel at one meter from the light, along its axis: the size of the image there over the texels.
        gpuShadow.normalOffset = std::clamp(shadow->normalOffset, 0.0f, ShadowSettings::kMaxNormalOffset) *
                                 2.0f * std::tan(shadow->halfAngle) / side;
        gpuShadow.texelSize = 1.0f / side;
        frameLights.shadowLight = shadow->light;
        frameLights.shadowMap = shadow->texture;
    }

    const bool multisampled = targets.samples > 1;
    const GraphTexture depth = multisampled ? targets.multisampledDepth : targets.depth;
    LightingPushConstants constants;
    constants.frame = frameConstants;
    constants.lights = gpuSceneLights(frameLights);
    constants.samples = targets.samples;
    constants.exposure = params.exposure;
    constants.flags = params.everySample ? kLightingEverySample : 0u;
    // What both passes of the MSAA read, and the pass without.
    const auto readInputs = [&](PassBuilder& pass)
    {
        pass.read(targets.albedo).read(targets.normal).read(targets.material).read(depth);
        if (multisampled)
        {
            pass.read(targets.multisampledHdr);
        }
        if (targets.indirect)
        {
            pass.read(targets.indirect);
        }
        if (params.ambientOcclusion)
        {
            pass.read(params.ambientOcclusion);
        }
        if (shadow)
        {
            pass.read(shadow->texture);
        }
    };
    // Draws the full-screen triangle with `pipeline`, once the textures have their indices.
    const auto draw = [device = impl.device, &graph, targets, depth,
                       ambientOcclusion = params.ambientOcclusion, constants, shadow, gpuShadow,
                       memory](rhi::CommandList& commands, rhi::PipelineHandle pipeline)
    {
        if (shadow)
        {
            GpuShadow written = gpuShadow;
            written.shadowMap = device->textureIndex(graph.texture(shadow->texture));
            std::memcpy(memory.data() + kDataOffset + offsetof(GpuLightData, shadow), &written,
                        sizeof(written));
        }
        LightingPushConstants pushed = constants;
        pushed.albedo = device->textureIndex(graph.texture(targets.albedo));
        pushed.normal = device->textureIndex(graph.texture(targets.normal));
        pushed.material = device->textureIndex(graph.texture(targets.material));
        pushed.depth = device->textureIndex(graph.texture(depth));
        if (targets.samples > 1)
        {
            pushed.emitted = device->textureIndex(graph.texture(targets.multisampledHdr));
        }
        if (targets.indirect)
        {
            pushed.indirect = device->textureIndex(graph.texture(targets.indirect));
        }
        if (ambientOcclusion)
        {
            pushed.ambientOcclusion = device->textureIndex(graph.texture(ambientOcclusion));
        }
        commands.bindPipeline(pipeline);
        commands.pushConstants(pushed);
        commands.draw(3);
    };

    PassBuilder pass = graph.addPass(kName);
    readInputs(pass);
    if (!multisampled)
    {
        // hdr keeps the emitted light and the background: the pass adds to them.
        pass.colorAttachment(targets.hdr, rhi::LoadOp::Load)
            .execute([draw, pipeline = impl.pipeline](rhi::CommandList& commands)
                     { draw(commands, pipeline); });
        return frameLights;
    }
    // With MSAA the first pass writes all of hdr, with the emitted light and the background of
    // multisampledHdr, and every pixel of the mask of the edges; the second draws over the edges.
    const platform::Extent2D reserved = graph.reservedSize(targets.hdr);
    const GraphTexture edges = graph.createTexture(
        TransientTextureDesc{targets.size.width, targets.size.height, kEdgeMaskFormat,
                             rhi::TextureUsage::None, "MSAA edges", 1, reserved.width, reserved.height});
    pass.colorAttachment(targets.hdr, rhi::LoadOp::DontCare)
        .depthAttachment(edges, rhi::LoadOp::DontCare)
        .execute([draw, pipeline = impl.multisampledPipeline](rhi::CommandList& commands)
                 { draw(commands, pipeline); });
    PassBuilder edgesPass = graph.addPass(kEdgesName);
    readInputs(edgesPass);
    edgesPass.colorAttachment(targets.hdr, rhi::LoadOp::Load)
        .depthAttachment(edges, rhi::LoadOp::Load)
        .execute([draw, pipeline = impl.edgesPipeline](rhi::CommandList& commands)
                 { draw(commands, pipeline); });
    return frameLights;
}

FrameLights LightingPass::noLights() const
{
    KAY_ASSERT(m_impl != nullptr);
    // The shaders read no light, but llvmpipe reads the first one also when the loop over them makes no turn:
    // there must be memory. That of any frame will do.
    FrameLights lights;
    lights.lights = m_impl->device->bufferAddress(m_impl->buffers[0]);
    lights.data = lights.lights + kDataOffset;
    lights.directionalLights = lights.lights + kDirectionalOffset;
    lights.lit = false;
    return lights;
}

u32 LightingPass::reflectionCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->reflectionCount;
}

u32 LightingPass::lightCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->lightCount;
}

} // namespace kay::render
