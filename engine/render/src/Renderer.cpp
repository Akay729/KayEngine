// SPDX-License-Identifier: MIT
#include "kay/render/Renderer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/FrameConstantsBuffer.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/GBufferViewPass.h"
#include "kay/render/LightingPass.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Pipeline.h"

namespace kay::render
{
namespace
{

// The pass that copies the frame's image onto the output.
constexpr std::string_view kOutputPassName = "Output";

} // namespace

struct Renderer::Impl
{
    rhi::Device* device = nullptr;
    rhi::TextureUsage extraUsage = rhi::TextureUsage::None;
    std::optional<FrameConstantsBuffer> frameConstants;
    std::optional<GBufferPass> gbufferPass;
    std::optional<AmbientOcclusionPass> ambientOcclusionPass;
    std::optional<LightingPass> lightingPass;
    std::optional<GBufferViewPass> gbufferViewPass;
    // shaders/fullscreen.slang: a full-screen triangle that copies the image onto the output.
    rhi::PipelineHandle outputPipeline;
    u32 frameNumber = 0;
    // About the last addFrame: the lights of the view, and those the pass "Lighting" used.
    u32 lightCount = 0;
    u32 shadedLightCount = 0;

    ~Impl()
    {
        if (outputPipeline)
        {
            device->destroyPipeline(outputPipeline);
        }
    }
    Impl() = default;
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(Impl&&) = delete;
};

std::optional<Renderer> Renderer::create(rhi::Device& device, const RendererDesc& desc)
{
    KAY_ASSERT_MSG(desc.outputFormat != rhi::Format::Undefined && !rhi::isDepthFormat(desc.outputFormat),
                   "RendererDesc::outputFormat must be a color format");
    const std::filesystem::path gbufferPath = desc.shaderFolder / "gbuffer.spv";
    const std::filesystem::path ambientOcclusionPath = desc.shaderFolder / "ambient_occlusion.spv";
    const std::filesystem::path lightingPath = desc.shaderFolder / "lighting.spv";
    const std::filesystem::path gbufferViewPath = desc.shaderFolder / "gbuffer_view.spv";
    const std::filesystem::path outputPath = desc.shaderFolder / "fullscreen.spv";
    const std::optional<std::vector<std::byte>> gbufferShader = readBinaryFile(gbufferPath);
    const std::optional<std::vector<std::byte>> ambientOcclusionShader = readBinaryFile(ambientOcclusionPath);
    const std::optional<std::vector<std::byte>> lightingShader = readBinaryFile(lightingPath);
    const std::optional<std::vector<std::byte>> gbufferViewShader = readBinaryFile(gbufferViewPath);
    const std::optional<std::vector<std::byte>> outputShader = readBinaryFile(outputPath);
    if (!gbufferShader || !ambientOcclusionShader || !lightingShader || !gbufferViewShader || !outputShader)
    {
        return std::nullopt; // readBinaryFile has logged why
    }

    // The members are destroyed in the reverse order if a step fails.
    auto impl = std::make_unique<Impl>();
    impl->device = &device;
    impl->extraUsage = desc.extraUsage;
    impl->frameConstants = FrameConstantsBuffer::create(device);
    GBufferPassDesc gbufferDesc;
    gbufferDesc.shader = *gbufferShader;
    gbufferDesc.shaderPath = gbufferPath;
    impl->gbufferPass = GBufferPass::create(device, gbufferDesc);
    AmbientOcclusionPassDesc ambientOcclusionDesc;
    ambientOcclusionDesc.shader = *ambientOcclusionShader;
    ambientOcclusionDesc.shaderPath = ambientOcclusionPath;
    impl->ambientOcclusionPass = AmbientOcclusionPass::create(device, ambientOcclusionDesc);
    LightingPassDesc lightingDesc;
    lightingDesc.shader = *lightingShader;
    lightingDesc.shaderPath = lightingPath;
    impl->lightingPass = LightingPass::create(device, lightingDesc);
    GBufferViewPassDesc gbufferViewDesc;
    gbufferViewDesc.shader = *gbufferViewShader;
    gbufferViewDesc.shaderPath = gbufferViewPath;
    impl->gbufferViewPass = GBufferViewPass::create(device, gbufferViewDesc);
    rhi::GraphicsPipelineDesc outputDesc;
    outputDesc.shader = *outputShader;
    outputDesc.shaderPath = outputPath;
    outputDesc.colorFormats = {desc.outputFormat};
    outputDesc.cullMode = rhi::CullMode::None;
    outputDesc.debugName = kOutputPassName;
    impl->outputPipeline = device.createGraphicsPipeline(outputDesc);
    if (!impl->frameConstants || !impl->gbufferPass || !impl->ambientOcclusionPass || !impl->lightingPass ||
        !impl->gbufferViewPass || !impl->outputPipeline)
    {
        return std::nullopt; // the device has logged why
    }
    return Renderer(std::move(impl));
}

Renderer::Renderer(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

Renderer::~Renderer() = default;

Renderer::Renderer(Renderer&& other) noexcept = default;

Renderer& Renderer::operator=(Renderer&& other) noexcept = default;

void Renderer::declarePasses(RenderSettings& settings) const
{
    settings.declarePass(GBufferPass::kName);
    settings.declarePass(AmbientOcclusionPass::kName);
    settings.declarePass(LightingPass::kName);
}

std::optional<FrameResult> Renderer::addFrame(RenderGraph& graph, const FrameOutput& output,
                                              const RenderView& view, const GpuAssets& assets,
                                              const RenderSettings& settings)
{
    KAY_ASSERT_MSG(m_impl != nullptr, "Renderer::addFrame on a moved-from renderer");
    Impl& impl = *m_impl;
    FrameResult result;
    result.imageSize = settings.sceneExtent(output.size);
    const u64 frameConstants = impl.frameConstants->write(view.camera, result.imageSize, impl.frameNumber);
    ++impl.frameNumber;

    // The G-buffer is made of temporary textures of the graph: the pool that executes it keeps them between
    // frames and replaces them when the size changes. Turned off from the panel, the pass "GBuffer" only
    // clears them: "Output" still reads hdr, which then holds the background.
    const GBufferTargets gbuffer = createGBufferTargets(graph, result.imageSize, impl.extraUsage);
    GBufferPassParams gbufferParams;
    gbufferParams.background = {view.background.r, view.background.g, view.background.b, 1.0f};
    gbufferParams.drawInstances = settings.isPassEnabled(GBufferPass::kName);
    if (!impl.gbufferPass->addPass(graph, gbuffer, frameConstants, view, assets, gbufferParams))
    {
        return std::nullopt; // the pass has logged why
    }

    // How much of the ambient light reaches each pixel. Turned off, both of its passes are: the texture stays
    // invalid, and only the occlusion of the materials' maps darkens the ambient light.
    GraphTexture ambientOcclusion;
    if (settings.isPassEnabled(AmbientOcclusionPass::kName))
    {
        ambientOcclusion =
            impl.ambientOcclusionPass->addPasses(graph, gbuffer, frameConstants, settings.ambientOcclusion);
    }

    // The pass "GBuffer" leaves in hdr the emitted light; "Lighting" adds the light of the lights and of the
    // ambient. Turned off, hdr keeps the emitted light alone.
    impl.lightCount = static_cast<u32>(view.lights.size());
    impl.shadedLightCount = 0;
    if (settings.isPassEnabled(LightingPass::kName))
    {
        LightingParams lightingParams;
        lightingParams.ambientLuminance =
            std::clamp(settings.ambientLuminance, 0.0f, RenderSettings::kMaxAmbientLuminance);
        lightingParams.ambientOcclusion = ambientOcclusion;
        lightingParams.multipleBounces = settings.ambientOcclusion.multipleBounces;
        impl.lightingPass->addPass(graph, gbuffer, frameConstants, view.lights, lightingParams);
        impl.shadedLightCount = impl.lightingPass->lightCount();
    }

    // The image the frame shows: hdr, or a target of the G-buffer or the ambient occlusion as the pass
    // "GBufferView" draws them.
    result.image = gbuffer.hdr;
    if (settings.gbufferView != GBufferView::Final)
    {
        GBufferViewParams viewParams;
        viewParams.view = settings.gbufferView;
        viewParams.depthRange = settings.depthViewRange;
        viewParams.ambientOcclusion = ambientOcclusion;
        viewParams.extraUsage = impl.extraUsage;
        result.image = impl.gbufferViewPass->addPass(graph, gbuffer, frameConstants, viewParams);
    }

    // Every pixel of the output is written: its old contents are not needed.
    graph.addPass(kOutputPassName)
        .read(result.image)
        .colorAttachment(output.texture, rhi::LoadOp::DontCare)
        .execute(
            [device = impl.device, &graph, image = result.image,
             pipeline = impl.outputPipeline](rhi::CommandList& commands)
            {
                OutputPushConstants constants;
                constants.sourceTexture = device->textureIndex(graph.texture(image));
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.draw(3);
            });
    return result;
}

u32 Renderer::drawCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->gbufferPass->drawCount();
}

u32 Renderer::skippedInstances() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->gbufferPass->skippedInstances();
}

u32 Renderer::lightCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->lightCount;
}

u32 Renderer::shadedLightCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->shadedLightCount;
}

} // namespace kay::render
