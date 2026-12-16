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
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Pipeline.h"

namespace kay::render
{
namespace
{

// Where the GpuShadow starts in a buffer of the lights, after kMaxLights of them.
constexpr usize kShadowOffset = LightingPass::kMaxLights * sizeof(GpuLight);

// A RenderLight as shaders/lighting.slang reads it: the range and the cones become the factors of the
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
    // Each frame in flight has its buffer of kMaxLights lights, then the GpuShadow: addPass writes the one of
    // the frame that finished kFramesInFlight frames ago.
    std::array<rhi::BufferHandle, rhi::kFramesInFlight> buffers{};
    u32 nextBuffer = 0;
    u32 lightCount = 0;
    // The number of lights of the last addPass's view, to warn once each time it changes beyond kMaxLights.
    usize viewLightCount = 0;

    void destroy()
    {
        device->destroyPipeline(pipeline); // invalid handles are ignored
        pipeline = {};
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
    pipelineDesc.colorFormats = {kGBufferHdrFormat};
    pipelineDesc.cullMode = rhi::CullMode::None;
    pipelineDesc.blend = rhi::BlendMode::Additive;
    pipelineDesc.debugName = kName;
    impl->pipeline = device.createGraphicsPipeline(pipelineDesc);
    if (!impl->pipeline)
    {
        return std::nullopt; // createGraphicsPipeline has logged why
    }
    for (rhi::BufferHandle& buffer : impl->buffers)
    {
        rhi::BufferDesc bufferDesc;
        bufferDesc.size = kShadowOffset + sizeof(GpuShadow);
        bufferDesc.memory = rhi::MemoryType::Upload;
        bufferDesc.debugName = "Lights";
        buffer = device.createBuffer(bufferDesc);
        if (!buffer)
        {
            impl->destroy();
            return std::nullopt; // createBuffer has logged why
        }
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

void LightingPass::addPass(RenderGraph& graph, const GBufferTargets& targets, u64 frameConstants,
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
    for (u32 i = 0; i < impl.lightCount; ++i)
    {
        const GpuLight light = gpuLight(lights[i]);
        std::memcpy(memory.data() + usize{i} * sizeof(GpuLight), &light, sizeof(GpuLight));
    }

    LightingPushConstants constants;
    constants.frame = frameConstants;
    constants.lights = impl.device->bufferAddress(buffer);
    constants.lightCount = impl.lightCount;
    constants.ambientLuminance = params.ambientLuminance;
    constants.multipleBounces = params.multipleBounces ? 1 : 0;
    PassBuilder pass = graph.addPass(kName);
    pass.read(targets.albedo).read(targets.normal).read(targets.material).read(targets.depth);
    if (params.ambientOcclusion)
    {
        pass.read(params.ambientOcclusion);
    }
    // The shadow map's texture index is known only when the graph executes: the lambda writes it.
    std::optional<ShadowMap> shadow;
    GpuShadow gpuShadow;
    if (params.shadow && params.shadow->texture && params.shadow->light < impl.lightCount)
    {
        shadow = params.shadow;
        pass.read(shadow->texture);
        const f32 side = static_cast<f32>(std::max(shadow->side, 1u));
        gpuShadow.shadowFromWorld = shadow->clipFromWorld;
        gpuShadow.filter = static_cast<u32>(shadow->filter);
        // One texel at one meter from the light, along its axis: the size of the image there over the texels.
        gpuShadow.normalOffset = std::clamp(shadow->normalOffset, 0.0f, ShadowSettings::kMaxNormalOffset) *
                                 2.0f * std::tan(shadow->halfAngle) / side;
        gpuShadow.texelSize = 1.0f / side;
        constants.shadow = constants.lights + kShadowOffset;
        constants.shadowLight = shadow->light;
    }
    // hdr keeps the emitted light and the background: the pass adds to them.
    pass.colorAttachment(targets.hdr, rhi::LoadOp::Load)
        .execute(
            [device = impl.device, &graph, targets, ambientOcclusion = params.ambientOcclusion, constants,
             pipeline = impl.pipeline, shadow, gpuShadow, memory](rhi::CommandList& commands) mutable
            {
                if (shadow)
                {
                    gpuShadow.shadowMap = device->textureIndex(graph.texture(shadow->texture));
                    std::memcpy(memory.data() + kShadowOffset, &gpuShadow, sizeof(gpuShadow));
                }
                constants.albedo = device->textureIndex(graph.texture(targets.albedo));
                constants.normal = device->textureIndex(graph.texture(targets.normal));
                constants.material = device->textureIndex(graph.texture(targets.material));
                constants.depth = device->textureIndex(graph.texture(targets.depth));
                if (ambientOcclusion)
                {
                    constants.ambientOcclusion = device->textureIndex(graph.texture(ambientOcclusion));
                }
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
            });
}

u32 LightingPass::lightCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->lightCount;
}

} // namespace kay::render
