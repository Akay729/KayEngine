// SPDX-License-Identifier: MIT
#include "kay/render/RenderCVars.h"

#include <array>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "kay/assets/Image.h"
#include "kay/core/CVar.h"
#include "kay/core/Types.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/ShadowPass.h"

namespace kay::render
{
namespace
{

static_assert(RenderSettings::kTextureSizes.back() == assets::kMaxCompressedImageSize);

constexpr CVarFlags kSaved = CVarFlags::Saved;
constexpr CVarFlags kDevelopment = CVarFlags::Development;

// The anisotropies the GPUs use: powers of two, up to the limit of all of them.
constexpr std::array<u32, 5> kAnisotropies = {1, 2, 4, 8, 16};

// A number that can only be one of `choices`: an enum whose names are the numbers. A value in between, which
// the program can set, counts as the nearest.
template <usize Count>
void addChoice(CVarRegistry& registry, const CVarDesc& desc, u32& value,
               const std::array<u32, Count>& choices)
{
    std::vector<std::string> names;
    for (const u32 choice : choices)
    {
        names.push_back(std::to_string(choice));
    }
    const auto nearest = [&value, choices]
    {
        const auto distance = [&value](u32 choice)
        {
            return choice > value ? choice - value : value - choice;
        };
        usize best = 0;
        for (usize i = 1; i < choices.size(); ++i)
        {
            if (distance(choices[i]) < distance(choices[best]))
            {
                best = i;
            }
        }
        return best;
    };
    registry.addEnum(desc, std::move(names), nearest,
                     [&value, choices](usize index) { value = choices[index]; });
}

void registerFrame(CVarRegistry& registry, RenderSettings& settings)
{
    registry.addBool({"r.vsync", "Shows the frames in step with the display", kSaved}, settings.vsync);
    registry.addEnum({"r.frameRateLimit", "What limits the frames per second", kSaved},
                     settings.frameRateLimit, kFrameRateLimits);
    registry.addInt({"r.customFrameRate", "Frames per second when r.frameRateLimit is custom", kSaved},
                    settings.customFrameRate, RenderSettings::kMinFrameRate, RenderSettings::kMaxFrameRate);
    registry.addReal(
        {"r.resolutionScale", "Size of the 3D image, as a fraction of each side of the output", kSaved},
        settings.resolutionScale, RenderSettings::kMinResolutionScale, 1.0f);
    addChoice(registry,
              {"r.anisotropy", "Sharpness of the textures seen at a grazing angle: 1 is off", kSaved},
              settings.anisotropy, kAnisotropies);
    addChoice(registry,
              {"r.textureMaxSize",
               "Largest side of the textures, in pixels: the larger levels stay on the disk", kSaved},
              settings.textureMaxSize, RenderSettings::kTextureSizes);
    registry.addInt({"r.uploadMiBPerFrame", "The most MiB that a frame copies to the GPU while a scene loads",
                     kDevelopment},
                    settings.uploadMiBPerFrame, 1u, RenderSettings::kMaxUploadMiBPerFrame);
    registry.addBool({"r.frustumCulling", "Leaves out what the camera cannot see", kDevelopment},
                     settings.frustumCulling);
    registry.addBool(
        {"r.freezeCulling", "Keeps the view of the culling still while the camera moves", kDevelopment},
        settings.freezeCulling);
    registry.addBool(
        {"r.levelsOfDetail", "Draws with fewer triangles the parts that are far or small", kDevelopment},
        settings.levelsOfDetail);
    registry.addReal(
        {"r.maxDetailError",
         "How far from its place a simpler surface may be drawn, in pixels of the 3D image", kDevelopment},
        settings.maxDetailError, RenderSettings::kMinDetailError, RenderSettings::kMaxDetailError);
    registry.addEnum({"r.gbufferView", "What the window shows: the image or what a pass wrote", kDevelopment},
                     settings.gbufferView, kGBufferViews);
    registry.addReal(
        {"r.depthViewRange", "The distance shown white by the depth view, in meters", kDevelopment},
        settings.depthViewRange, RenderSettings::kMinDepthViewRange, RenderSettings::kMaxDepthViewRange);
}

void registerAntiAliasing(CVarRegistry& registry, RenderSettings& settings)
{
    registry.addEnum({"r.antiAliasing", "How the jagged edges are smoothed", kSaved}, settings.antiAliasing,
                     kAntiAliasings);
    registry.addReal({"r.taa.sharpness", "How much the image blended by the TAA is sharpened", kSaved},
                     settings.taa.sharpness, 0.0f, TaaSettings::kMaxSharpness);
    addChoice(registry,
              {"r.msaa.samples", "Samples per pixel of the MSAA, as far as the GPU supports them", kSaved},
              settings.msaa.samples, MsaaSettings::kSampleCounts);
    registry.addBool(
        {"r.msaa.everySample", "Lights every sample of every pixel, to measure the worst case", kDevelopment},
        settings.msaa.everySample);
    registry.addBool(
        {"r.jitter", "Moves the image by a fraction of a pixel even without the TAA", kDevelopment},
        settings.jitter);
}

void registerLight(CVarRegistry& registry, RenderSettings& settings)
{
    registry.addReal({"r.ambientLuminance", "The uniform ambient light, in cd/m2"}, settings.ambientLuminance,
                     0.0f, RenderSettings::kMaxAmbientLuminance);
    registry.addReal({"r.emissiveScale", "Multiplies the light the materials emit"}, settings.emissiveScale,
                     0.0f, RenderSettings::kMaxEmissiveScale);

    registry.addInt({"r.clusterMaxLights", "The most lights that a block of the view holds", kDevelopment},
                    settings.lightClusters.maxLights, LightClusterSettings::kMinLights,
                    LightClusterSettings::kMaxLights);

    AmbientOcclusionSettings& occlusion = settings.ambientOcclusion;
    registry.addEnum({"r.ambientOcclusion.quality", "How many points the ambient occlusion looks at", kSaved},
                     occlusion.quality, kAmbientOcclusionQualities);
    registry.addBool(
        {"r.ambientOcclusion.halfResolution", "Computes the ambient occlusion for one pixel in four", kSaved},
        occlusion.halfResolution);
    registry.addBool(
        {"r.ambientOcclusion.multipleBounces", "Lightens the occluded corners of light materials", kSaved},
        occlusion.multipleBounces);
    registry.addReal(
        {"r.ambientOcclusion.radius", "How far a surface can hide the ambient light, in meters", kSaved},
        occlusion.radius, AmbientOcclusionSettings::kMinRadius, AmbientOcclusionSettings::kMaxRadius);
    registry.addReal(
        {"r.ambientOcclusion.intensity", "Strength of the ambient occlusion: 1 is the computed one", kSaved},
        occlusion.intensity, 0.0f, AmbientOcclusionSettings::kMaxIntensity);

    ShadowSettings& shadow = settings.shadow;
    addChoice(registry, {"r.shadow.resolution", "Side of the shadow map, in texels", kSaved},
              shadow.resolution, ShadowSettings::kResolutions);
    registry.addEnum({"r.shadow.filter", "How the edges of the shadow are softened", kSaved}, shadow.filter,
                     kShadowFilters);
    registry.addReal(
        {"r.shadow.depthBias", "Moves the shadow map away from the light, against acne", kDevelopment},
        shadow.depthBias, 0.0f, ShadowSettings::kMaxDepthBias);
    registry.addReal(
        {"r.shadow.slopeBias", "Moves it more where a surface is seen at a grazing angle", kDevelopment},
        shadow.slopeBias, 0.0f, ShadowSettings::kMaxSlopeBias);
    registry.addReal(
        {"r.shadow.normalOffset", "Moves the lit points along their normal, in texels", kDevelopment},
        shadow.normalOffset, 0.0f, ShadowSettings::kMaxNormalOffset);
}

void registerExposure(CVarRegistry& registry, RenderSettings& settings)
{
    ExposureSettings& exposure = settings.exposure;
    registry.addEnum({"r.exposure.mode", "Where the exposure comes from", kSaved}, exposure.mode,
                     kExposureModes);
    registry.addReal({"r.exposure.ev100", "The exposure value when r.exposure.mode is manual", kSaved},
                     exposure.ev100, ExposureSettings::kMinEv100, ExposureSettings::kMaxEv100);
    registry.addReal({"r.exposure.compensation", "Brightens the image, or darkens it, in EV", kSaved},
                     exposure.compensation, -ExposureSettings::kMaxCompensation,
                     ExposureSettings::kMaxCompensation);
    registry.addReal({"r.exposure.minEv100", "The lowest exposure value of the automatic mode", kSaved},
                     exposure.minEv100, ExposureSettings::kMinEv100, ExposureSettings::kMaxEv100);
    registry.addReal({"r.exposure.maxEv100", "The highest exposure value of the automatic mode", kSaved},
                     exposure.maxEv100, ExposureSettings::kMinEv100, ExposureSettings::kMaxEv100);
    registry.addReal(
        {"r.exposure.lowPercentile", "The fraction of the darkest pixels the average leaves out", kSaved},
        exposure.lowPercentile, 0.0f, 1.0f);
    registry.addReal(
        {"r.exposure.highPercentile", "The fraction beyond which it leaves out the brightest", kSaved},
        exposure.highPercentile, 0.0f, 1.0f);
    registry.addReal({"r.exposure.speedToLight", "How fast it adapts to a brighter scene, in 1/s", kSaved},
                     exposure.speedToLight, 0.0f, ExposureSettings::kMaxSpeed);
    registry.addReal({"r.exposure.speedToDark", "How fast it adapts to a darker scene, in 1/s", kSaved},
                     exposure.speedToDark, 0.0f, ExposureSettings::kMaxSpeed);
    registry.addEnum({"r.tonemapper", "The curve that brings the colors within those of the screen", kSaved},
                     settings.tonemapper, kTonemappers);
    registry.addBool({"r.dithering", "Hides the bands of the dark gradients in a grain", kSaved},
                     settings.dithering);
}

void registerRecording(CVarRegistry& registry, RenderSettings& settings)
{
    RecordingSettings& recording = settings.recording;
    registry.addBool(
        {"r.recording.parallel", "Several threads record the passes with many draws", kDevelopment},
        recording.parallel);
    registry.addInt(
        {"r.recording.minDraws", "The fewest draws given to a thread that records a pass", kDevelopment},
        recording.minDrawsPerPart, 1u, RecordingSettings::kMaxMinDrawsPerPart);
}

void registerPasses(CVarRegistry& registry, RenderSettings& settings)
{
    for (const PassSwitch& pass : settings.passes)
    {
        // Two are a matter of quality; the others, turned off, take the image apart.
        const bool quality = pass.name == AmbientOcclusionPass::kName || pass.name == ShadowPass::kName;
        const std::string name = std::format("r.pass.{}", pass.name);
        const std::string description = std::format("Runs the pass {}", pass.name);
        // By name: the switches move in memory when another pass is declared.
        registry.addBool(
            {name, description, quality ? kSaved : kDevelopment},
            [&settings, passName = pass.name] { return settings.isPassEnabled(passName); },
            [&settings, passName = pass.name](bool enabled) { settings.setPassEnabled(passName, enabled); });
    }
}

} // namespace

void registerCVars(CVarRegistry& registry, RenderSettings& settings)
{
    registerFrame(registry, settings);
    registerAntiAliasing(registry, settings);
    registerLight(registry, settings);
    registerExposure(registry, settings);
    registerRecording(registry, settings);
    registerPasses(registry, settings);
}

} // namespace kay::render
