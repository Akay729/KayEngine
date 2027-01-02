// SPDX-License-Identifier: MIT
// The settings of the renderer are described here and nowhere else: their variables come from these
// descriptions (RenderCVars.cpp).
#include "kay/render/Reflection.h"

#include <array>

#include "kay/assets/Image.h"
#include "kay/assets/Reflection.h"
#include "kay/math/Reflection.h"

namespace kay::render
{
namespace
{

static_assert(RenderSettings::kTextureSizes.back() == assets::kMaxCompressedImageSize);

constexpr FieldFlags kSaved = FieldFlags::Saved;
constexpr FieldFlags kDevelopment = FieldFlags::Development;

// The anisotropies the GPUs use: powers of two, up to the limit of all of them.
constexpr std::array<u32, 5> kAnisotropies = {1, 2, 4, 8, 16};

} // namespace

KAY_REFLECT_ENUM(FrameRateLimit, "render.FrameRateLimit", KAY_ENUM_VALUE(Off, "off"),
                 KAY_ENUM_VALUE(Display, "display"), KAY_ENUM_VALUE(Custom, "custom"))

KAY_REFLECT_ENUM(GBufferView, "render.GBufferView", KAY_ENUM_VALUE(Final, "final"),
                 KAY_ENUM_VALUE(Albedo, "albedo"), KAY_ENUM_VALUE(MapOcclusion, "map-occlusion"),
                 KAY_ENUM_VALUE(AmbientOcclusion, "ambient-occlusion"), KAY_ENUM_VALUE(Normal, "normal"),
                 KAY_ENUM_VALUE(Roughness, "roughness"), KAY_ENUM_VALUE(Metallic, "metallic"),
                 KAY_ENUM_VALUE(Depth, "depth"), KAY_ENUM_VALUE(ShadowMap, "shadow-map"),
                 KAY_ENUM_VALUE(Velocity, "velocity"), KAY_ENUM_VALUE(MsaaEdges, "msaa-edges"),
                 KAY_ENUM_VALUE(LightCount, "light-count"), KAY_ENUM_VALUE(LightmapUv, "lightmap-uv"),
                 KAY_ENUM_VALUE(Lightmap, "lightmap"))

KAY_REFLECT_ENUM(AmbientOcclusionQuality, "render.AmbientOcclusionQuality", KAY_ENUM_VALUE(Low, "low"),
                 KAY_ENUM_VALUE(Medium, "medium"), KAY_ENUM_VALUE(High, "high"),
                 KAY_ENUM_VALUE(Ultra, "ultra"))

KAY_REFLECT(AmbientOcclusionSettings, "render.AmbientOcclusionSettings", 1,
            KAY_FIELD(radius, .description = "How far a surface can hide the ambient light, in meters",
                      .unit = "m", .min = Self::kMinRadius, .max = Self::kMaxRadius, .flags = kSaved),
            KAY_FIELD(intensity, .description = "Strength of the ambient occlusion: 1 is the computed one",
                      .min = 0.0, .max = Self::kMaxIntensity, .flags = kSaved),
            KAY_FIELD(quality, .description = "How many points the ambient occlusion looks at",
                      .flags = kSaved),
            KAY_FIELD(halfResolution, .description = "Computes the ambient occlusion for one pixel in four",
                      .flags = kSaved),
            KAY_FIELD(multipleBounces, .description = "Lightens the occluded corners of light materials",
                      .flags = kSaved))

KAY_REFLECT_ENUM(ShadowFilter, "render.ShadowFilter", KAY_ENUM_VALUE(Pcf3x3, "pcf-3x3"),
                 KAY_ENUM_VALUE(Single, "single"))

KAY_REFLECT(ShadowSettings, "render.ShadowSettings", 1,
            KAY_FIELD(resolution, .description = "Side of the shadow map, in texels", .unit = "texel",
                      .choices = Self::kResolutions, .flags = kSaved),
            KAY_FIELD(filter, .description = "How the edges of the shadow are softened", .flags = kSaved),
            KAY_FIELD(depthBias, .description = "Moves the shadow map away from the light, against acne",
                      .min = 0.0, .max = Self::kMaxDepthBias, .flags = kDevelopment),
            KAY_FIELD(slopeBias, .description = "Moves it more where a surface is seen at a grazing angle",
                      .min = 0.0, .max = Self::kMaxSlopeBias, .flags = kDevelopment),
            KAY_FIELD(normalOffset, .description = "Moves the lit points along their normal, in texels",
                      .unit = "texel", .min = 0.0, .max = Self::kMaxNormalOffset, .flags = kDevelopment))

KAY_REFLECT_ENUM(ExposureMode, "render.ExposureMode", KAY_ENUM_VALUE(Automatic, "automatic"),
                 KAY_ENUM_VALUE(Camera, "camera"), KAY_ENUM_VALUE(Manual, "manual"))

KAY_REFLECT(ExposureSettings, "render.ExposureSettings", 1,
            KAY_FIELD(mode, .description = "Where the exposure comes from", .flags = kSaved),
            KAY_FIELD(ev100, .description = "The exposure value when r.exposure.mode is manual", .unit = "EV",
                      .min = Self::kMinEv100, .max = Self::kMaxEv100, .flags = kSaved),
            KAY_FIELD(compensation, .description = "Brightens the image, or darkens it, in EV", .unit = "EV",
                      .min = -Self::kMaxCompensation, .max = Self::kMaxCompensation, .flags = kSaved),
            KAY_FIELD(minEv100, .description = "The lowest exposure value of the automatic mode",
                      .unit = "EV", .min = Self::kMinEv100, .max = Self::kMaxEv100, .flags = kSaved),
            KAY_FIELD(maxEv100, .description = "The highest exposure value of the automatic mode",
                      .unit = "EV", .min = Self::kMinEv100, .max = Self::kMaxEv100, .flags = kSaved),
            KAY_FIELD(lowPercentile,
                      .description = "The fraction of the darkest pixels the average leaves out", .min = 0.0,
                      .max = 1.0, .flags = kSaved),
            KAY_FIELD(highPercentile, .description = "The fraction beyond which it leaves out the brightest",
                      .min = 0.0, .max = 1.0, .flags = kSaved),
            KAY_FIELD(speedToLight, .description = "How fast it adapts to a brighter scene, in 1/s",
                      .unit = "1/s", .min = 0.0, .max = Self::kMaxSpeed, .flags = kSaved),
            KAY_FIELD(speedToDark, .description = "How fast it adapts to a darker scene, in 1/s",
                      .unit = "1/s", .min = 0.0, .max = Self::kMaxSpeed, .flags = kSaved))

KAY_REFLECT_ENUM(Tonemapper, "render.Tonemapper", KAY_ENUM_VALUE(PbrNeutral, "pbr-neutral"),
                 KAY_ENUM_VALUE(Aces, "aces"), KAY_ENUM_VALUE(None, "none"))

KAY_REFLECT_ENUM(AntiAliasing, "render.AntiAliasing", KAY_ENUM_VALUE(None, "none"),
                 KAY_ENUM_VALUE(Taa, "taa"), KAY_ENUM_VALUE(Msaa, "msaa"), KAY_ENUM_VALUE(Fxaa, "fxaa"),
                 KAY_ENUM_VALUE(Smaa, "smaa"), KAY_ENUM_VALUE(Fsr3, "fsr3"), KAY_ENUM_VALUE(Sgsr2, "sgsr2"))

KAY_REFLECT_ENUM(FxaaQuality, "render.FxaaQuality", KAY_ENUM_VALUE(Low, "low"),
                 KAY_ENUM_VALUE(Medium, "medium"), KAY_ENUM_VALUE(High, "high"))

KAY_REFLECT_ENUM(SmaaQuality, "render.SmaaQuality", KAY_ENUM_VALUE(Low, "low"),
                 KAY_ENUM_VALUE(Medium, "medium"), KAY_ENUM_VALUE(High, "high"),
                 KAY_ENUM_VALUE(Ultra, "ultra"))

KAY_REFLECT(SmaaSettings, "render.SmaaSettings", 1,
            KAY_FIELD(quality, .description = "How much work SMAA does for each edge", .flags = kSaved))

KAY_REFLECT(FxaaSettings, "render.FxaaSettings", 1,
            KAY_FIELD(quality, .description = "How much work FXAA does for each edge", .flags = kSaved))

KAY_REFLECT(MsaaSettings, "render.MsaaSettings", 1,
            KAY_FIELD(samples,
                      .description = "Samples per pixel of the MSAA, as far as the GPU supports them",
                      .choices = Self::kSampleCounts, .flags = kSaved),
            KAY_FIELD(everySample,
                      .description = "Lights every sample of every pixel, to measure the worst case",
                      .flags = kDevelopment))

KAY_REFLECT(LightClusterSettings, "render.LightClusterSettings", 1,
            KAY_FIELD(maxLights, .description = "The most lights that a block of the view holds",
                      .min = Self::kMinLights, .max = Self::kMaxLights, .flags = kDevelopment,
                      .variable = "r.clusterMaxLights"))

KAY_REFLECT(DynamicResolutionSettings, "render.DynamicResolutionSettings", 1,
            KAY_FIELD(enabled, .description = "Makes the 3D image smaller when the GPU does not keep up",
                      .flags = kSaved),
            KAY_FIELD(minScale, .description = "The smallest the 3D image gets, as r.resolutionScale",
                      .min = Self::kMinScale, .max = 1.0, .flags = kSaved),
            KAY_FIELD(targetFrameRate, .description = "The frames per second that the GPU should reach",
                      .unit = "fps", .min = Self::kMinFrameRate, .max = Self::kMaxFrameRate, .flags = kSaved),
            KAY_FIELD(forcedScale, .description = "The scale to show, whatever the GPU takes; 0 for none",
                      .min = 0.0, .max = 1.0, .flags = kDevelopment))

KAY_REFLECT(TaaSettings, "render.TaaSettings", 1,
            KAY_FIELD(sharpness, .description = "How much the image blended by the TAA is sharpened",
                      .min = 0.0, .max = Self::kMaxSharpness, .flags = kSaved))

KAY_REFLECT(RecordingSettings, "render.RecordingSettings", 1,
            KAY_FIELD(parallel, .description = "Several threads record the passes with many draws",
                      .flags = kDevelopment),
            KAY_FIELD_NAMED("minDraws", minDrawsPerPart,
                            .description = "The fewest draws given to a thread that records a pass",
                            .min = 1.0, .max = Self::kMaxMinDrawsPerPart, .flags = kDevelopment))

KAY_REFLECT(
    RenderSettings, "render.RenderSettings", 1,
    KAY_FIELD(vsync, .description = "Shows the frames in step with the display", .flags = kSaved),
    KAY_FIELD(lowLatency,
              .description = "Waits for the GPU and the screen before reading the input, not after",
              .flags = kSaved),
    KAY_FIELD(anisotropy, .description = "Sharpness of the textures seen at a grazing angle: 1 is off",
              .choices = kAnisotropies, .flags = kSaved),
    KAY_FIELD(textureMaxSize,
              .description = "Largest side of the textures, in pixels: the larger levels stay on the disk",
              .unit = "px", .choices = Self::kTextureSizes, .flags = kSaved),
    KAY_FIELD(textureStreaming,
              .description = "Keeps on the GPU only the levels of the textures that the image needs",
              .flags = kSaved),
    KAY_FIELD(textureBudgetMiB,
              .description = "Video memory for the textures of the scenes: 0 is what the GPU has free",
              .unit = "MiB", .max = Self::kMaxTextureBudgetMiB, .flags = kSaved),
    KAY_FIELD(uploadMiBPerFrame,
              .description = "The most MiB that a frame copies to the GPU while a scene loads", .unit = "MiB",
              .min = 1.0, .max = Self::kMaxUploadMiBPerFrame, .flags = kDevelopment),
    KAY_FIELD(frameRateLimit, .description = "What limits the frames per second", .flags = kSaved),
    KAY_FIELD(customFrameRate, .description = "Frames per second when r.frameRateLimit is custom",
              .unit = "fps", .min = Self::kMinFrameRate, .max = Self::kMaxFrameRate, .flags = kSaved),
    KAY_FIELD(resolutionScale,
              .description = "Size of the 3D image, as a fraction of each side of the output; above 1, SSAA",
              .min = Self::kMinResolutionScale, .max = Self::kMaxResolutionScale, .flags = kSaved),
    KAY_FIELD(frustumCulling, .description = "Leaves out what the camera cannot see", .flags = kDevelopment),
    KAY_FIELD(freezeCulling, .description = "Keeps the view of the culling still while the camera moves",
              .flags = kDevelopment),
    KAY_FIELD(levelsOfDetail, .description = "Draws with fewer triangles the parts that are far or small",
              .flags = kDevelopment),
    KAY_FIELD(
        maxDetailError,
        .description = "How far from its place a simpler surface may be drawn, in pixels of the 3D image",
        .unit = "px", .min = Self::kMinDetailError, .max = Self::kMaxDetailError, .flags = kDevelopment),
    KAY_FIELD(antiAliasing, .description = "How the jagged edges are smoothed", .flags = kSaved),
    KAY_FIELD(dynamicResolution), KAY_FIELD(taa), KAY_FIELD(msaa), KAY_FIELD(fxaa), KAY_FIELD(smaa),
    KAY_FIELD(jitter, .description = "Moves the image by a fraction of a pixel even without the TAA",
              .flags = kDevelopment),
    KAY_FIELD(gbufferView, .description = "What the window shows: the image or what a pass wrote",
              .flags = kDevelopment),
    KAY_FIELD(depthViewRange, .description = "The distance shown white by the depth view, in meters",
              .unit = "m", .min = Self::kMinDepthViewRange, .max = Self::kMaxDepthViewRange,
              .flags = kDevelopment),
    KAY_FIELD(ambientLuminance, .description = "The uniform ambient light, in cd/m2", .unit = "cd/m2",
              .min = 0.0, .max = Self::kMaxAmbientLuminance),
    KAY_FIELD(lightmaps, .description = "Lights what has a lightmap with it, and not with the ambient light"),
    KAY_FIELD(lightProbes, .description = "Lights what has no lightmap with the probes around it"),
    KAY_FIELD(reflectionProbes, .description = "What is shiny reflects the room, where there are lightmaps"),
    KAY_FIELD(ambientOcclusion), KAY_FIELD(shadow), KAY_FIELD(lightClusters),
    KAY_FIELD(emissiveScale, .description = "Multiplies the light the materials emit", .min = 0.0,
              .max = Self::kMaxEmissiveScale),
    KAY_FIELD(exposure),
    KAY_FIELD(tonemapper, .description = "The curve that brings the colors within those of the screen",
              .flags = kSaved),
    KAY_FIELD(dithering, .description = "Hides the bands of the dark gradients in a grain", .flags = kSaved),
    KAY_FIELD(recording))

KAY_REFLECT(RenderLight, "render.Light", 1,
            KAY_FIELD(type,
                      .description = "Where it shines: from a point, in a cone, or everywhere from one side"),
            KAY_FIELD(position, .description = "Where it is", .unit = "m"),
            KAY_FIELD(direction, .description = "The unit vector it shines along"),
            KAY_FIELD(color, .description = "Its color, without its strength", .min = 0.0,
                      .hint = FieldHint::Color),
            KAY_FIELD(intensity, .description = "How strong it is; in lux for a directional light",
                      .unit = "cd", .min = 0.0),
            KAY_FIELD(range, .description = "How far it reaches; 0 for no limit", .unit = "m", .min = 0.0),
            KAY_FIELD(innerConeAngle, .description = "Where a spot starts to fade, from its axis",
                      .unit = "rad", .min = 0.0, .max = math::kPi / 2.0f, .hint = FieldHint::Angle),
            KAY_FIELD(outerConeAngle, .description = "Where a spot ends, from its axis", .unit = "rad",
                      .min = 0.0, .max = math::kPi / 2.0f, .hint = FieldHint::Angle),
            KAY_FIELD(castsShadow, .description = "Casts a shadow: at most one light does"),
            KAY_FIELD(bakeMode, .description = "What the lightmaps have of it"))

} // namespace kay::render
