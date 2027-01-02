// SPDX-License-Identifier: MIT
#include "kay/render/Renderer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "GpuTypes.h"
#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Memory.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/math/Bounds.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/DebugDraw.h"
#include "kay/render/DebugDrawPass.h"
#include "kay/render/DynamicResolution.h"
#include "kay/render/ExposurePass.h"
#include "kay/render/FrameConstantsBuffer.h"
#include "kay/render/FrameGeometry.h"
#include "kay/render/Fsr3Upscaler.h"
#include "kay/render/FxaaPass.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/GBufferViewPass.h"
#include "kay/render/LightingPass.h"
#include "kay/render/LightmapViewPass.h"
#include "kay/render/PickingPass.h"
#include "kay/render/Sgsr2Upscaler.h"
#include "kay/render/ShadowPass.h"
#include "kay/render/SmaaPass.h"
#include "kay/render/TaaPass.h"
#include "kay/render/TonemapPass.h"
#include "kay/render/TransparentPass.h"

namespace kay::render
{
namespace
{

// The second use of TonemapPass, or of the filter after it, which draws FrameResult::capture.
constexpr std::string_view kCapturePassName = "Capture";

} // namespace

struct Renderer::Impl
{
    rhi::Device* device = nullptr;
    rhi::TextureUsage extraUsage = rhi::TextureUsage::None;
    std::optional<FrameConstantsBuffer> frameConstants;
    std::optional<FrameGeometry> geometry; // what the passes draw
    std::optional<GBufferPass> gbufferPass;
    std::optional<AmbientOcclusionPass> ambientOcclusionPass;
    std::optional<LightClustersPass> lightClustersPass;
    std::optional<LightingPass> lightingPass;
    std::optional<TransparentPass> transparentPass;
    std::optional<GBufferViewPass> gbufferViewPass;
    std::optional<LightmapViewPass> lightmapViewPass;
    std::optional<ExposurePass> exposurePass;
    std::optional<TonemapPass> tonemapPass;
    // The same for kCaptureFormat: FrameResult::capture, and the image that the filters after it read.
    std::optional<TonemapPass> tonemapImagePass;
    std::optional<FxaaPass> fxaaPass;
    std::optional<FxaaPass> fxaaCapturePass; // with RendererDesc::capture
    std::optional<SmaaPass> smaaPass;
    bool capture = false; // RendererDesc::capture
    std::optional<DebugDrawPass> debugDrawPass;
    std::optional<ShadowPass> shadowPass;
    std::optional<TaaPass> taaPass;
    std::optional<Fsr3Upscaler> fsr3;
    std::optional<Sgsr2Upscaler> sgsr2;
    DynamicResolution dynamicResolution;
    platform::Extent2D imageSize{0, 0};     // of the last frame
    std::optional<PickingPass> pickingPass; // with RendererDesc::picking
    std::optional<math::Vec2> pickPosition; // for the next addFrame
    u32 frameNumber = 0;
    // The sample counts every target of the G-buffer supports (msaaSampleCounts); the count of the last
    // frame; and the last MsaaSettings::samples asked for, to warn once each time an unsupported one comes.
    u32 supportedSamples = 1;
    u32 samples = 1;
    u32 requestedSamples = 0;
    rhi::Format indirectFormat = rhi::Format::Undefined; // gbufferIndirectFormat
    // The exposure that brought the last image to the screen, for the weights of the TAA in the next frame;
    // nullopt before the first one.
    std::optional<f32> lastExposure;
    // The frustum the parts are compared with, and the matrix it comes from: the camera's, or the one it had
    // when RenderSettings::freezeCulling was turned on.
    std::optional<math::Frustum> cullingFrustum;
    DetailView detailView; // from the same camera
    std::optional<math::Mat4> cullingClipFromWorld;
    f64 cullingMilliseconds = 0.0;
    // About the last addFrame: the view and projection of the shadow map, if a light cast a shadow.
    std::optional<math::Mat4> shadowClipFromWorld;
    // About the last addFrame: the lights of the view, those the pass "Lighting" used, and the exposure.
    u32 lightCount = 0;
    u32 shadedLightCount = 0;
    bool lightmapsShown = false;
    u32 reflectionCount = 0;
    std::vector<RenderLight> lightsWithoutBaked; // those of the view, when it shows the lightmaps
    bool clustered = false;                      // it made the lists of the clusters
    u32 transparentDrawCount = 0;
    u64 transparentTriangleCount = 0;
    std::optional<ExposureReading> exposure;

    // The one that `antiAliasing` uses; nullptr for those that do not blend frames.
    [[nodiscard]] Upscaler* upscaler(AntiAliasing antiAliasing)
    {
        switch (antiAliasing)
        {
            case AntiAliasing::Taa:
                return &*taaPass;
            case AntiAliasing::Fsr3:
                return &*fsr3;
            case AntiAliasing::Sgsr2:
                return &*sgsr2;
            case AntiAliasing::None:
            case AntiAliasing::Msaa:
            case AntiAliasing::Fxaa:
            case AntiAliasing::Smaa:
                break;
        }
        return nullptr;
    }
};

std::optional<Renderer> Renderer::create(rhi::Device& device, const RendererDesc& desc)
{
    KAY_PROFILE_ZONE("Create renderer");
    KAY_ASSERT_MSG(desc.outputFormat != rhi::Format::Undefined && !rhi::isDepthFormat(desc.outputFormat),
                   "RendererDesc::outputFormat must be a color format");
    const std::filesystem::path gbufferPath = desc.shaderFolder / "gbuffer.spv";
    const std::filesystem::path gbufferLightmapsPath = desc.shaderFolder / "gbuffer_lightmaps.spv";
    const std::filesystem::path ambientOcclusionPath = desc.shaderFolder / "ambient_occlusion.spv";
    const std::filesystem::path lightClustersPath = desc.shaderFolder / "light_clusters.spv";
    const std::filesystem::path lightingPath = desc.shaderFolder / "lighting.spv";
    const std::filesystem::path lightingVertexPath = desc.shaderFolder / "lighting_vertex.spv";
    const std::filesystem::path forwardPath = desc.shaderFolder / "forward.spv";
    const std::filesystem::path gbufferViewPath = desc.shaderFolder / "gbuffer_view.spv";
    const std::filesystem::path lightmapViewPath = desc.shaderFolder / "lightmap_view.spv";
    const std::filesystem::path exposurePath = desc.shaderFolder / "exposure.spv";
    const std::filesystem::path tonemapPath = desc.shaderFolder / "tonemap.spv";
    const std::filesystem::path debugDrawPath = desc.shaderFolder / "debug_draw.spv";
    const std::filesystem::path shadowPath = desc.shaderFolder / "shadow.spv";
    const std::filesystem::path taaPath = desc.shaderFolder / "taa.spv";
    const std::filesystem::path sgsr2Path = desc.shaderFolder / "sgsr2.spv";
    const std::filesystem::path fxaaPath = desc.shaderFolder / "fxaa.spv";
    const std::filesystem::path smaaPath = desc.shaderFolder / "smaa.spv";
    const std::optional<std::vector<std::byte>> gbufferShader = readBinaryFile(gbufferPath);
    const std::optional<std::vector<std::byte>> gbufferLightmapsShader = readBinaryFile(gbufferLightmapsPath);
    const std::optional<std::vector<std::byte>> ambientOcclusionShader = readBinaryFile(ambientOcclusionPath);
    const std::optional<std::vector<std::byte>> lightClustersShader = readBinaryFile(lightClustersPath);
    const std::optional<std::vector<std::byte>> lightingShader = readBinaryFile(lightingPath);
    const std::optional<std::vector<std::byte>> lightingVertexShader = readBinaryFile(lightingVertexPath);
    const std::optional<std::vector<std::byte>> forwardShader = readBinaryFile(forwardPath);
    const std::optional<std::vector<std::byte>> gbufferViewShader = readBinaryFile(gbufferViewPath);
    const std::optional<std::vector<std::byte>> lightmapViewShader = readBinaryFile(lightmapViewPath);
    const std::optional<std::vector<std::byte>> exposureShader = readBinaryFile(exposurePath);
    const std::optional<std::vector<std::byte>> tonemapShader = readBinaryFile(tonemapPath);
    const std::optional<std::vector<std::byte>> debugDrawShader = readBinaryFile(debugDrawPath);
    const std::optional<std::vector<std::byte>> shadowShader = readBinaryFile(shadowPath);
    const std::optional<std::vector<std::byte>> taaShader = readBinaryFile(taaPath);
    const std::optional<std::vector<std::byte>> sgsr2Shader = readBinaryFile(sgsr2Path);
    const std::optional<std::vector<std::byte>> fxaaShader = readBinaryFile(fxaaPath);
    const std::optional<std::vector<std::byte>> smaaShader = readBinaryFile(smaaPath);
    if (!gbufferShader || !gbufferLightmapsShader || !ambientOcclusionShader || !lightClustersShader ||
        !lightingShader || !lightingVertexShader || !forwardShader || !gbufferViewShader ||
        !lightmapViewShader || !exposureShader || !tonemapShader || !debugDrawShader || !shadowShader ||
        !taaShader || !sgsr2Shader || !fxaaShader || !smaaShader)
    {
        return std::nullopt; // readBinaryFile has logged why
    }

    // The members are destroyed in the reverse order if a step fails.
    auto impl = std::make_unique<Impl>();
    impl->device = &device;
    impl->extraUsage = desc.extraUsage;
    impl->frameConstants = FrameConstantsBuffer::create(device);
    impl->geometry.emplace(device);
    GBufferPassDesc gbufferDesc;
    gbufferDesc.shader = *gbufferShader;
    gbufferDesc.shaderPath = gbufferPath;
    gbufferDesc.lightmapShader = *gbufferLightmapsShader;
    gbufferDesc.lightmapShaderPath = gbufferLightmapsPath;
    impl->gbufferPass = GBufferPass::create(device, gbufferDesc);
    AmbientOcclusionPassDesc ambientOcclusionDesc;
    ambientOcclusionDesc.shader = *ambientOcclusionShader;
    ambientOcclusionDesc.shaderPath = ambientOcclusionPath;
    impl->ambientOcclusionPass = AmbientOcclusionPass::create(device, ambientOcclusionDesc);
    LightClustersPassDesc lightClustersDesc;
    lightClustersDesc.shader = *lightClustersShader;
    lightClustersDesc.shaderPath = lightClustersPath;
    impl->lightClustersPass = LightClustersPass::create(device, lightClustersDesc);
    LightingPassDesc lightingDesc;
    lightingDesc.shader = *lightingShader;
    lightingDesc.shaderPath = lightingPath;
    lightingDesc.vertexShader = *lightingVertexShader;
    lightingDesc.vertexShaderPath = lightingVertexPath;
    impl->lightingPass = LightingPass::create(device, lightingDesc);
    TransparentPassDesc transparentDesc;
    transparentDesc.shader = *forwardShader;
    transparentDesc.shaderPath = forwardPath;
    transparentDesc.vertexShader = *gbufferShader;
    transparentDesc.vertexShaderPath = gbufferPath;
    impl->transparentPass = TransparentPass::create(device, transparentDesc);
    GBufferViewPassDesc gbufferViewDesc;
    gbufferViewDesc.shader = *gbufferViewShader;
    gbufferViewDesc.shaderPath = gbufferViewPath;
    impl->gbufferViewPass = GBufferViewPass::create(device, gbufferViewDesc);
    LightmapViewPassDesc lightmapViewDesc;
    lightmapViewDesc.shader = *lightmapViewShader;
    lightmapViewDesc.shaderPath = lightmapViewPath;
    impl->lightmapViewPass = LightmapViewPass::create(device, lightmapViewDesc);
    ExposurePassDesc exposureDesc;
    exposureDesc.shader = *exposureShader;
    exposureDesc.shaderPath = exposurePath;
    impl->exposurePass = ExposurePass::create(device, exposureDesc);
    TonemapPassDesc tonemapDesc;
    tonemapDesc.shader = *tonemapShader;
    tonemapDesc.shaderPath = tonemapPath;
    tonemapDesc.outputFormat = desc.outputFormat;
    impl->tonemapPass = TonemapPass::create(device, tonemapDesc);
    tonemapDesc.outputFormat = kCaptureFormat;
    impl->tonemapImagePass = TonemapPass::create(device, tonemapDesc);
    FxaaPassDesc fxaaDesc;
    fxaaDesc.shader = *fxaaShader;
    fxaaDesc.shaderPath = fxaaPath;
    fxaaDesc.outputFormat = desc.outputFormat;
    impl->fxaaPass = FxaaPass::create(device, fxaaDesc);
    impl->capture = desc.capture;
    if (desc.capture)
    {
        fxaaDesc.outputFormat = kCaptureFormat;
        impl->fxaaCapturePass = FxaaPass::create(device, fxaaDesc);
    }
    SmaaPassDesc smaaDesc;
    smaaDesc.shader = *smaaShader;
    smaaDesc.shaderPath = smaaPath;
    smaaDesc.outputFormats[0] = desc.outputFormat;
    if (desc.capture)
    {
        smaaDesc.outputFormats[1] = kCaptureFormat;
    }
    impl->smaaPass = SmaaPass::create(device, smaaDesc);
    DebugDrawPassDesc debugDrawDesc;
    debugDrawDesc.shader = *debugDrawShader;
    debugDrawDesc.shaderPath = debugDrawPath;
    impl->debugDrawPass = DebugDrawPass::create(device, debugDrawDesc);
    ShadowPassDesc shadowDesc;
    shadowDesc.shader = *shadowShader;
    shadowDesc.shaderPath = shadowPath;
    impl->shadowPass = ShadowPass::create(device, shadowDesc);
    TaaPassDesc taaDesc;
    taaDesc.shader = *taaShader;
    taaDesc.shaderPath = taaPath;
    taaDesc.extraUsage = desc.extraUsage;
    impl->taaPass = TaaPass::create(device, taaDesc);
    impl->fsr3 = Fsr3Upscaler::create(device, {desc.shaderFolder, desc.extraUsage});
    impl->sgsr2 = Sgsr2Upscaler::create(device, {*sgsr2Shader, sgsr2Path, desc.extraUsage});
    if (desc.picking)
    {
        PickingPassDesc pickingDesc;
        pickingDesc.shaderPath = desc.shaderFolder / "picking.spv";
        const std::optional<std::vector<std::byte>> pickingShader = readBinaryFile(pickingDesc.shaderPath);
        if (!pickingShader)
        {
            return std::nullopt; // readBinaryFile has logged why
        }
        pickingDesc.shader = *pickingShader;
        impl->pickingPass = PickingPass::create(device, pickingDesc);
    }
    impl->supportedSamples = msaaSampleCounts(device);
    impl->indirectFormat = gbufferIndirectFormat(device);
    if (!impl->frameConstants || !impl->gbufferPass || !impl->ambientOcclusionPass ||
        !impl->lightClustersPass || !impl->lightingPass || !impl->transparentPass || !impl->gbufferViewPass ||
        !impl->lightmapViewPass || !impl->exposurePass || !impl->tonemapPass || !impl->tonemapImagePass ||
        !impl->fxaaPass || !impl->smaaPass || (desc.capture && !impl->fxaaCapturePass) ||
        !impl->debugDrawPass || !impl->shadowPass || !impl->taaPass || !impl->fsr3 || !impl->sgsr2 ||
        (desc.picking && !impl->pickingPass))
    {
        return std::nullopt; // the device has logged why
    }
    return Renderer(std::move(impl));
}

Renderer::Renderer(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

Renderer::~Renderer() = default;

Renderer::Renderer(Renderer&& other) noexcept = default;

Renderer& Renderer::operator=(Renderer&& other) noexcept = default;

void Renderer::declarePasses(RenderSettings& settings)
{
    settings.declarePass(GBufferPass::kName);
    settings.declarePass(ShadowPass::kName);
    settings.declarePass(AmbientOcclusionPass::kName);
    settings.declarePass(LightClustersPass::kName);
    settings.declarePass(LightingPass::kName);
    settings.declarePass(TransparentPass::kName);
    settings.declarePass(DebugDrawPass::kName);
}

std::optional<FrameResult> Renderer::addFrame(RenderGraph& graph, const FrameOutput& output,
                                              const RenderView& view, const GpuAssets& assets,
                                              const RenderSettings& settings, DebugDraw* debugDraw,
                                              const BakedLight& bakedLight)
{
    KAY_PROFILE_ZONE("Add frame passes");
    KAY_ASSERT_MSG(m_impl != nullptr, "Renderer::addFrame on a moved-from renderer");
    Impl& impl = *m_impl;
    FrameResult result;
    // With the dynamic resolution the images are as large as they may ever be, and the frame uses a part.
    const platform::Extent2D largestSize = settings.sceneExtent(output.size);
    result.imageSize = largestSize;
    if (settings.hasDynamicResolution())
    {
        const f32 largestScale = std::max(settings.resolutionScale, RenderSettings::kMinResolutionScale);
        impl.dynamicResolution.update(settings.dynamicResolution, largestScale, impl.device->frameTimings());
        result.imageSize = dynamicExtent(output.size, impl.dynamicResolution.scale(), largestSize);
    }
    else
    {
        impl.dynamicResolution.reset();
    }
    impl.imageSize = result.imageSize;
    // The jitter moves the image by a fraction of a pixel every frame, for the upscalers; a view of the
    // G-buffer stays still, without them, and so does the MSAA, which needs neither. The velocity is computed
    // with the jitter, and for its own view.
    const bool viewShown = settings.gbufferView != GBufferView::Final;
    Upscaler* const upscaler = viewShown ? nullptr : impl.upscaler(settings.antiAliasing);
    const bool msaa = settings.antiAliasing == AntiAliasing::Msaa;
    const bool fxaa = settings.antiAliasing == AntiAliasing::Fxaa && !viewShown;
    const bool smaa = settings.antiAliasing == AntiAliasing::Smaa && !viewShown;
    const bool jitter = (settings.jitter || upscaler != nullptr) && !viewShown && !msaa;
    const bool velocity = jitter || settings.gbufferView == GBufferView::Velocity;
    impl.samples = 1;
    if (msaa)
    {
        impl.samples = nearestSampleCount(impl.supportedSamples, settings.msaa.samples);
        if (impl.samples != settings.msaa.samples && settings.msaa.samples != impl.requestedSamples)
        {
            logWarn("MSAA: this GPU does not support {} samples for every target of the G-buffer, it uses {}",
                    settings.msaa.samples, impl.samples);
        }
        impl.requestedSamples = settings.msaa.samples;
    }
    const GpuLightmaps* const lightmaps = bakedLight.lightmaps;
    impl.lightmapsShown = settings.lightmaps && lightmaps != nullptr && !lightmaps->isEmpty();
    if (!impl.gbufferPass->preparePipelines(impl.samples, impl.lightmapsShown))
    {
        return std::nullopt; // preparePipelines has logged why
    }
    // What the lightmaps have of a light cannot come from the light too.
    std::span<const RenderLight> lights = view.lights;
    const auto isBaked = [](const RenderLight& light)
    {
        return light.bakeMode == assets::BakeMode::Baked;
    };
    if (impl.lightmapsShown && std::ranges::any_of(lights, isBaked))
    {
        impl.lightsWithoutBaked.clear();
        std::ranges::remove_copy_if(lights, std::back_inserter(impl.lightsWithoutBaked), isBaked);
        lights = impl.lightsWithoutBaked;
    }
    // A 3D image smaller than the output: the upscaler brings it there, from the detail that successive
    // frames see.
    const bool upscales = upscaler != nullptr && result.imageSize.width <= output.size.width &&
                          result.imageSize.height <= output.size.height && result.imageSize != output.size;
    result.shownSize = upscales ? output.size : result.imageSize;
    const u32 jitterSamples = jitterSampleCount(result.imageSize, result.shownSize);
    result.jitter = jitter ? jitterOffset(impl.frameNumber, jitterSamples) : math::Vec2(0.0f);
    // The textures as sharp as the output can show them.
    const f32 mipBias =
        upscales ? std::log2(static_cast<f32>(result.imageSize.height) / static_cast<f32>(output.size.height))
                 : 0.0f;
    // The projection the frame is drawn with: the camera's, moved by the jitter.
    const math::Mat4 projection =
        jitter ? jitterProjection(view.camera.projection, result.jitter, result.imageSize)
               : view.camera.projection;
    const u64 frameConstants = impl.frameConstants->write(view.camera, result.imageSize, impl.frameNumber,
                                                          result.jitter, largestSize, mipBias);
    ++impl.frameNumber;

    // The G-buffer is made of temporary textures of the graph: the pool that executes it keeps them between
    // frames and replaces them when the size changes. Turned off from the panel, the pass "GBuffer" only
    // clears them: "Tonemap" still reads hdr, which then holds the background.
    const GBufferTargets gbuffer =
        createGBufferTargets(graph, result.imageSize, impl.extraUsage, velocity, impl.samples,
                             impl.lightmapsShown ? impl.indirectFormat : rhi::Format::Undefined, largestSize);
    const bool lighting = settings.isPassEnabled(LightingPass::kName);
    result.velocity = gbuffer.velocity;
    const Stopwatch cullingStopwatch;
    if (!impl.geometry->update(view, assets, impl.lightmapsShown ? lightmaps : nullptr,
                               impl.lightmapsShown && settings.lightProbes))
    {
        return std::nullopt; // the geometry has logged why
    }
    if (!impl.cullingFrustum || !settings.freezeCulling)
    {
        impl.cullingClipFromWorld = view.camera.projection * view.camera.view;
        impl.cullingFrustum = math::Frustum::fromViewProjection(*impl.cullingClipFromWorld);
        impl.detailView =
            DetailView::of(view.camera.position, view.camera.projection, result.imageSize.height, 1.0f);
    }
    GBufferPassParams gbufferParams;
    gbufferParams.background = {view.background.r, view.background.g, view.background.b, 1.0f};
    gbufferParams.emissiveScale = std::clamp(settings.emissiveScale, 0.0f, RenderSettings::kMaxEmissiveScale);
    gbufferParams.drawInstances = settings.isPassEnabled(GBufferPass::kName);
    // With MSAA "Lighting" writes all of hdr from the emitted light of every sample.
    gbufferParams.resolveHdr = !lighting;
    if (settings.frustumCulling)
    {
        gbufferParams.frustum = impl.cullingFrustum;
    }
    std::optional<f32> maxDetailError;
    if (settings.levelsOfDetail)
    {
        maxDetailError = std::clamp(settings.maxDetailError, RenderSettings::kMinDetailError,
                                    RenderSettings::kMaxDetailError);
        impl.detailView.maxError = *maxDetailError;
        gbufferParams.detail = impl.detailView;
    }
    // The upscalers compute from the depth the velocity of what stands still; the view Velocity shows the
    // target.
    gbufferParams.velocityOfMovingPartsOnly = upscaler != nullptr;
    gbufferParams.lightmaps = lightmaps;
    impl.gbufferPass->addPass(graph, gbuffer, frameConstants, *impl.geometry, assets, gbufferParams);
    impl.cullingMilliseconds = cullingStopwatch.elapsedMilliseconds();
    if (impl.pickingPass)
    {
        impl.pickingPass->beginFrame();
        if (const std::optional<math::Vec2> position = std::exchange(impl.pickPosition, std::nullopt))
        {
            impl.pickingPass->addPasses(graph, *impl.geometry, view, assets,
                                        view.camera.projection * view.camera.view, *position, output.size,
                                        gbufferParams.detail);
        }
    }
    // The shadow of the first spot light that casts one among those the pass "Lighting" uses: the depth seen
    // from the light, which "Lighting" compares with the points of the image and the view "Shadow map"
    // shows. Only when one of them needs it.
    impl.shadowClipFromWorld.reset();
    std::optional<ShadowMap> shadowMap;
    const bool shadowNeeded = lighting || settings.gbufferView == GBufferView::ShadowMap;
    if (settings.isPassEnabled(ShadowPass::kName) && shadowNeeded)
    {
        const usize usable = std::min<usize>(lights.size(), LightingPass::kMaxLights);
        for (usize i = 0; i < usable; ++i)
        {
            const RenderLight& light = lights[i];
            if (!light.castsShadow || light.type != assets::LightType::Spot)
            {
                continue;
            }
            const ShadowCamera camera = shadowCamera(light);
            ShadowMap map;
            map.texture = impl.shadowPass->addPass(graph, *impl.geometry, assets, camera, settings.shadow,
                                                   maxDetailError);
            map.light = static_cast<u32>(i);
            map.clipFromWorld = camera.clipFromWorld;
            map.halfAngle = camera.halfAngle;
            map.side = settings.shadow.side();
            map.filter = settings.shadow.filter;
            map.normalOffset = settings.shadow.normalOffset;
            shadowMap = map;
            impl.shadowClipFromWorld = camera.clipFromWorld;
            break;
        }
    }

    // How much of the ambient light reaches each pixel. Turned off, all of its passes are: the texture stays
    // invalid, and only the occlusion of the materials' maps darkens the ambient light.
    GraphTexture ambientOcclusion;
    if (settings.isPassEnabled(AmbientOcclusionPass::kName))
    {
        ambientOcclusion =
            impl.ambientOcclusionPass->addPasses(graph, gbuffer, frameConstants, settings.ambientOcclusion);
    }

    // The lists of the lights that reach each block of the view, for "Lighting" and for the view that counts
    // them. Turned off, every pixel computes all the lights.
    std::optional<LightClusters> clusters;
    impl.clustered = false;
    if (settings.isPassEnabled(LightClustersPass::kName) && !lights.empty() &&
        (lighting || settings.gbufferView == GBufferView::LightCount))
    {
        const u32 maxLights = std::clamp(settings.lightClusters.maxLights, LightClusterSettings::kMinLights,
                                         LightClusterSettings::kMaxLights);
        clusters = impl.lightClustersPass->addPass(graph, frameConstants, view.camera.view, projection,
                                                   lights, maxLights);
        if (!clusters)
        {
            return std::nullopt; // the pass has logged why
        }
        impl.clustered = true;
    }

    // The pass "GBuffer" leaves in hdr the emitted light; "Lighting" adds the light of the lights and of the
    // ambient. Turned off, hdr keeps the emitted light alone.
    impl.lightCount = static_cast<u32>(view.lights.size());
    impl.shadedLightCount = 0;
    impl.reflectionCount = 0;
    FrameLights frameLights = impl.lightingPass->noLights();
    if (lighting)
    {
        LightingParams lightingParams;
        lightingParams.ambientLuminance =
            std::clamp(settings.ambientLuminance, 0.0f, RenderSettings::kMaxAmbientLuminance);
        lightingParams.ambientOcclusion = ambientOcclusion;
        lightingParams.multipleBounces = settings.ambientOcclusion.multipleBounces;
        lightingParams.shadow = shadowMap;
        lightingParams.clusters = clusters;
        lightingParams.reflections =
            impl.lightmapsShown && settings.reflectionProbes ? bakedLight.reflections : nullptr;
        lightingParams.clipFromWorld = projection * view.camera.view;
        lightingParams.cameraPosition = view.camera.position;
        lightingParams.exposure = impl.lastExposure.value_or(exposureFromEv100(view.camera.ev100));
        lightingParams.everySample = settings.msaa.everySample;
        frameLights = impl.lightingPass->addPass(graph, gbuffer, frameConstants, lights, lightingParams);
        impl.shadedLightCount = impl.lightingPass->lightCount();
        impl.reflectionCount = impl.lightingPass->reflectionCount();
    }

    // The transparent surfaces, over the lit image. The views of the G-buffer do not have them.
    const bool cameraMoved = view.camera.previousClipFromWorld &&
                             *view.camera.previousClipFromWorld != view.camera.projection * view.camera.view;
    GraphTexture reactive;
    impl.transparentDrawCount = 0;
    impl.transparentTriangleCount = 0;
    if (settings.isPassEnabled(TransparentPass::kName) && !viewShown)
    {
        TransparentPassParams transparentParams;
        transparentParams.lights = frameLights;
        transparentParams.emissiveScale = gbufferParams.emissiveScale;
        transparentParams.frustum = gbufferParams.frustum;
        transparentParams.detail = gbufferParams.detail;
        transparentParams.taa = upscaler != nullptr;
        transparentParams.cameraMoved = cameraMoved;
        reactive = impl.transparentPass->addPass(graph, gbuffer, frameConstants, *impl.geometry, assets,
                                                 transparentParams);
        impl.transparentDrawCount = impl.transparentPass->drawCount();
        impl.transparentTriangleCount = impl.transparentPass->triangleCount();
    }

    // The upscaler blends hdr with the frames before. Frames without it leave its history stale.
    result.image = gbuffer.hdr;
    bool antialiased = false;
    for (const AntiAliasing other : kAntiAliasings)
    {
        Upscaler* const unused = impl.upscaler(other);
        if (unused != nullptr && unused != upscaler)
        {
            unused->reset();
        }
    }
    if (upscaler != nullptr)
    {
        UpscalerParams upscalerParams;
        upscalerParams.current = gbuffer.hdr;
        upscalerParams.velocity = gbuffer.velocity;
        upscalerParams.depth = gbuffer.depth;
        upscalerParams.reactive = reactive;
        upscalerParams.size = result.imageSize;
        upscalerParams.outputSize = result.shownSize;
        upscalerParams.frameConstants = frameConstants;
        upscalerParams.jitter = result.jitter;
        upscalerParams.jitterSampleCount = jitterSamples;
        // The camera has moved: what stands still has a velocity, which the upscaler computes from the depth
        // with the matrices of FrameConstantsBuffer::write.
        if (cameraMoved)
        {
            upscalerParams.previousClipFromClip = *view.camera.previousClipFromWorld *
                                                  glm::inverse(view.camera.view) * glm::inverse(projection);
        }
        upscalerParams.nearPlane = view.camera.nearPlane;
        upscalerParams.tanHalfView = {1.0f / view.camera.projection[0][0],
                                      1.0f / view.camera.projection[1][1]};
        upscalerParams.deltaSeconds = view.deltaSeconds;
        upscalerParams.exposure = impl.lastExposure.value_or(exposureFromEv100(view.camera.ev100));
        upscalerParams.resetHistory = view.cameraCut;
        const GraphTexture image = upscaler->addPass(graph, upscalerParams);
        if (image.isValid())
        {
            result.image = image;
            antialiased = true;
        }
        else
        {
            result.shownSize = result.imageSize;
        }
    }

    // The image the frame shows: hdr or the upscaler's, exposed and tonemapped, or a target of the G-buffer
    // or the ambient occlusion as the pass "GBufferView" draws them, or the meshes again as "LightmapView"
    // does, which are already what the screen must show. The view of the lightmaps' light is a light, and
    // goes on as hdr does.
    TonemapParams tonemapParams;
    impl.exposure.reset();
    if (settings.gbufferView == GBufferView::LightmapUv)
    {
        // The parts the pass "GBuffer" has drawn.
        LightmapViewParams viewParams;
        viewParams.clipFromWorld = projection * view.camera.view;
        viewParams.size = result.imageSize;
        viewParams.reserved = largestSize;
        viewParams.drawInstances = gbufferParams.drawInstances;
        viewParams.frustum = gbufferParams.frustum;
        viewParams.detail = gbufferParams.detail;
        viewParams.extraUsage = impl.extraUsage;
        result.image = impl.lightmapViewPass->addPass(graph, *impl.geometry, view, assets, viewParams);
    }
    else if (viewShown)
    {
        GBufferViewParams viewParams;
        viewParams.view = settings.gbufferView;
        viewParams.depthRange = settings.depthViewRange;
        viewParams.ambientOcclusion = ambientOcclusion;
        if (shadowMap)
        {
            viewParams.shadowMap = shadowMap->texture;
        }
        viewParams.clusters = clusters;
        viewParams.lightCount = static_cast<u32>(std::min<usize>(lights.size(), LightingPass::kMaxLights));
        if (clusters)
        {
            viewParams.lightCount =
                static_cast<u32>(std::ranges::count(lights.begin(), lights.begin() + viewParams.lightCount,
                                                    assets::LightType::Directional, &RenderLight::type));
        }
        viewParams.extraUsage = impl.extraUsage;
        result.image = impl.gbufferViewPass->addPass(graph, gbuffer, frameConstants, viewParams);
    }
    if (!viewShown || settings.gbufferView == GBufferView::Lightmap)
    {
        tonemapParams.tonemapper = settings.tonemapper;
        tonemapParams.dithering = settings.dithering;
        tonemapParams.sharpness = antialiased ? settings.taa.sharpness : 0.0f;
        const ExposureSettings& exposure = settings.exposure;
        // The compensation, in every mode: one EV more doubles the image.
        tonemapParams.exposure = std::exp2(std::clamp(
            exposure.compensation, -ExposureSettings::kMaxCompensation, ExposureSettings::kMaxCompensation));
        if (exposure.mode == ExposureMode::Automatic)
        {
            tonemapParams.automaticExposure = impl.exposurePass->addPass(
                graph, result.image, result.shownSize, exposure, view.deltaSeconds);
            impl.exposure = impl.exposurePass->reading();
        }
        else
        {
            const f32 ev100 =
                std::clamp(exposure.mode == ExposureMode::Camera ? view.camera.ev100 : exposure.ev100,
                           ExposureSettings::kMinEv100, ExposureSettings::kMaxEv100);
            tonemapParams.exposure *= exposureFromEv100(ev100);
            impl.exposure = ExposureReading{ev100, ev100, 0};
        }
        // For the weights of the TAA in the next frame: the whole exposure of this one, the automatic one as
        // the GPU worked it out some frames ago.
        if (exposure.mode != ExposureMode::Automatic)
        {
            impl.lastExposure = tonemapParams.exposure;
        }
        else if (impl.exposure)
        {
            impl.lastExposure = tonemapParams.exposure * exposureFromEv100(impl.exposure->ev100);
        }
    }
    if (tonemapParams.automaticExposure == 0)
    {
        // The automatic exposure has missed this frame: when it comes back it starts over.
        impl.exposurePass->reset();
    }

    // The lines of the debug drawing, hidden by the depth of the scene, in an image that the last pass lays
    // over the final one. Without lines there is neither the pass nor its image.
    if (debugDraw != nullptr)
    {
        debugDraw->beginFrame(view.deltaSeconds);
        if (settings.isPassEnabled(DebugDrawPass::kName))
        {
            tonemapParams.overlay = impl.debugDrawPass->addPass(graph, gbuffer.depth, result.imageSize,
                                                                frameConstants, debugDraw->lines());
        }
    }

    // FXAA and SMAA look at the finished image: "Tonemap" draws it into one of its own, and they onto the
    // output. The lines of the debug drawing go over their result: they stay as sharp as they are.
    const GraphTexture overlay = tonemapParams.overlay;
    GraphTexture image;
    SmaaTargets smaaTargets;
    if (fxaa || smaa)
    {
        tonemapParams.overlay = {};
        tonemapParams.storeLuma = true;
        image =
            graph.createTexture(TransientTextureDesc{output.size.width, output.size.height, kCaptureFormat,
                                                     rhi::TextureUsage::None, "Tonemapped image", 1});
        impl.tonemapImagePass->addPass(graph, result.image, result.shownSize, image, output.size,
                                       tonemapParams);
    }
    if (fxaa)
    {
        impl.fxaaPass->addPass(graph, image, output.size, output.texture, settings.fxaa, overlay);
    }
    else if (smaa)
    {
        smaaTargets = impl.smaaPass->addWeightPasses(graph, image, output.size, settings.smaa);
        impl.smaaPass->addBlendPass(graph, image, smaaTargets, output.size, output.texture, 0, overlay);
    }
    else
    {
        impl.tonemapPass->addPass(graph, result.image, result.shownSize, output.texture, output.size,
                                  tonemapParams);
    }
    if (impl.capture)
    {
        result.capture =
            graph.createTexture(TransientTextureDesc{output.size.width, output.size.height, kCaptureFormat,
                                                     rhi::TextureUsage::CopySource, "Capture", 1});
        if (fxaa)
        {
            impl.fxaaCapturePass->addPass(graph, image, output.size, result.capture, settings.fxaa, overlay,
                                          kCapturePassName);
        }
        else if (smaa)
        {
            impl.smaaPass->addBlendPass(graph, image, smaaTargets, output.size, result.capture, 1, overlay,
                                        kCapturePassName);
        }
        else
        {
            impl.tonemapImagePass->addPass(graph, result.image, result.shownSize, result.capture, output.size,
                                           tonemapParams, kCapturePassName);
        }
    }
    return result;
}

platform::Extent2D Renderer::imageSize() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->imageSize;
}

void Renderer::pick(const math::Vec2& position)
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT_MSG(m_impl->pickingPass.has_value(), "Renderer::pick without RendererDesc::picking");
    m_impl->pickPosition = position;
}

std::optional<PickResult> Renderer::takePick()
{
    KAY_ASSERT(m_impl != nullptr);
    KAY_ASSERT_MSG(m_impl->pickingPass.has_value(), "Renderer::takePick without RendererDesc::picking");
    return m_impl->pickingPass->takeResult();
}

u32 Renderer::drawCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->gbufferPass->drawCount();
}

u64 Renderer::triangleCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->gbufferPass->triangleCount() + m_impl->transparentTriangleCount;
}

u32 Renderer::transparentDrawCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->transparentDrawCount;
}

u32 Renderer::culledCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->gbufferPass->culledCount();
}

u32 Renderer::skippedInstances() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->geometry->skippedInstances();
}

f64 Renderer::cullingMilliseconds() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->cullingMilliseconds;
}

std::optional<math::Mat4> Renderer::cullingClipFromWorld() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->cullingClipFromWorld;
}

std::optional<math::Mat4> Renderer::shadowClipFromWorld() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->shadowClipFromWorld;
}

u32 Renderer::historyFrames() const
{
    KAY_ASSERT(m_impl != nullptr);
    return std::max(
        {m_impl->taaPass->historyFrames(), m_impl->fsr3->historyFrames(), m_impl->sgsr2->historyFrames()});
}

u32 Renderer::msaaSamples() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->samples;
}

u32 Renderer::shadowDrawCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->shadowClipFromWorld ? m_impl->shadowPass->drawCount() : 0;
}

u64 Renderer::shadowTriangleCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->shadowClipFromWorld ? m_impl->shadowPass->triangleCount() : 0;
}

u32 Renderer::lightCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->lightCount;
}

bool Renderer::showsLightmaps() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->lightmapsShown;
}

u32 Renderer::reflectionCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->reflectionCount;
}

u32 Renderer::shadedLightCount() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->shadedLightCount;
}

std::optional<LightClusterStatistics> Renderer::lightClusters() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->clustered ? m_impl->lightClustersPass->statistics() : std::nullopt;
}

std::optional<ExposureReading> Renderer::exposure() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->exposure;
}

u64 Renderer::systemMemoryBytes() const
{
    KAY_ASSERT(m_impl != nullptr);
    return m_impl->geometry->systemMemoryBytes() + m_impl->gbufferPass->systemMemoryBytes() +
           m_impl->shadowPass->systemMemoryBytes() + m_impl->transparentPass->systemMemoryBytes() +
           m_impl->lightmapViewPass->systemMemoryBytes() + heapBytes(m_impl->lightsWithoutBaked);
}

} // namespace kay::render
