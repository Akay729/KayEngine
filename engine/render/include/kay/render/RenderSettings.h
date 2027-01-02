// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"
#include "kay/platform/Window.h"

namespace kay::rhi
{
class Device;
}

namespace kay::render
{

// How RenderSettings limits the frames per second (rhi::Device::setFrameRateLimit).
enum class FrameRateLimit : u8
{
    Off,     // no limit: with vsync the display sets the pace, without it the GPU draws as fast as it can
    Display, // the refresh rate of the display the window is on; no limit while it is unknown
    Custom,  // RenderSettings::customFrameRate
};

// Every FrameRateLimit, in the order of the enum: for menus and for parsing.
inline constexpr std::array kFrameRateLimits = {FrameRateLimit::Off, FrameRateLimit::Display,
                                                FrameRateLimit::Custom};

// "Off", "Display", "Custom".
[[nodiscard]] std::string_view toString(FrameRateLimit limit);

// What the frame shows: its final image or, to inspect what the passes before "Lighting" wrote, a target of
// the G-buffer or the ambient occlusion, as GBufferViewPass draws it; or the layout of the lightmaps, which
// LightmapViewPass draws. The same names work on the command line (gbufferViewFromString).
enum class GBufferView : u8
{
    Final,            // the frame's image: the hdr target, lit by the pass "Lighting"
    Albedo,           // base color
    MapOcclusion,     // the occlusion of the materials' maps (glTF's occlusionTexture), gray
    AmbientOcclusion, // the one computed every frame (AmbientOcclusionPass), gray; white when turned off
    Normal,           // world-space normal: x, y and z from -1 to 1 as red, green and blue from 0 to 1
    Roughness,        // gray
    Metallic,         // gray
    Depth, // distance along the camera's axis, gray: black at the camera, white at depthViewRange and beyond
    // The shadow map, stretched over the image: the distances the light sees, gray as for Depth. White when
    // no light casts a shadow.
    ShadowMap,
    // How far each pixel has moved since the frame before (GBufferTargets::velocity): red and green for x and
    // y, middle gray where nothing moves, full at kVelocityViewPixels pixels a frame.
    Velocity,
    // With MSAA: red where the samples of a pixel hold different surfaces, the pixels the pass "Lighting"
    // computes sample by sample; elsewhere the albedo, darkened. Without MSAA nothing is red.
    MsaaEdges,
    // How many lights the pass "Lighting" computes in each pixel: black for none, blue for 1, green for 4,
    // yellow for 16, red for 64 and more. Without the pass "LightClusters" they are all those of the view.
    LightCount,
    // The texels of the lightmaps (GpuMesh::lightmapUvs) as a checkerboard over the surfaces, with a tint for
    // each instance; flat dark red where a mesh has no layout.
    LightmapUv,
    // The light of the lightmaps on the surfaces, as if they were all white (GBufferTargets::indirect): a
    // light, shown with the exposure and the tonemapping of the final image. Black where there is none, and
    // everywhere when the frame shows no lightmaps.
    Lightmap,
};

// The movement, in pixels a frame, that the view Velocity shows with full red or green.
inline constexpr f32 kVelocityViewPixels = 8.0f;

// Every GBufferView, in the order of the enum: for menus and for parsing.
inline constexpr std::array kGBufferViews = {
    GBufferView::Final,      GBufferView::Albedo,    GBufferView::MapOcclusion, GBufferView::AmbientOcclusion,
    GBufferView::Normal,     GBufferView::Roughness, GBufferView::Metallic,     GBufferView::Depth,
    GBufferView::ShadowMap,  GBufferView::Velocity,  GBufferView::MsaaEdges,    GBufferView::LightCount,
    GBufferView::LightmapUv, GBufferView::Lightmap};

// "Final", "Albedo", "Map occlusion", "Ambient occlusion", "Normal", "Roughness", "Metallic", "Depth",
// "Shadow map", "Velocity", "MSAA edges", "Light count", "Lightmap UV", "Lightmap".
[[nodiscard]] std::string_view toString(GBufferView view);
// The view whose toString is `name`, ignoring case and with a hyphen in place of a space, as on a command
// line ("map-occlusion"); nullopt for any other text.
[[nodiscard]] std::optional<GBufferView> gbufferViewFromString(std::string_view name);

// How many points around each pixel the ambient occlusion looks at: more of them see the thin objects and the
// corners better, and leave less noise, at a higher cost.
enum class AmbientOcclusionQuality : u8
{
    Low,    // 1 slice, 2 steps on each side: 4 points
    Medium, // 2 slices, 2 steps: 8 points
    High,   // 3 slices, 3 steps: 18 points
    Ultra,  // 9 slices, 3 steps: 54 points, to compare the others with
};

// Every AmbientOcclusionQuality, in the order of the enum: for menus and for parsing.
inline constexpr std::array kAmbientOcclusionQualities = {
    AmbientOcclusionQuality::Low, AmbientOcclusionQuality::Medium, AmbientOcclusionQuality::High,
    AmbientOcclusionQuality::Ultra};

// "Low", "Medium", "High", "Ultra".
[[nodiscard]] std::string_view toString(AmbientOcclusionQuality quality);
// The quality whose toString is `name`, ignoring case; nullopt for any other text.
[[nodiscard]] std::optional<AmbientOcclusionQuality> ambientOcclusionQualityFromString(std::string_view name);

// The ambient occlusion computed every frame from the depth and the normals of the G-buffer
// (AmbientOcclusionPass), which darkens the ambient light in the corners and where objects touch. Its switch
// is the one of the pass "AmbientOcclusion" (RenderSettings::isPassEnabled).
struct AmbientOcclusionSettings
{
    // Range of radius, in meters.
    static constexpr f32 kMinRadius = 0.05f;
    static constexpr f32 kMaxRadius = 5.0f;
    // Largest intensity.
    static constexpr f32 kMaxIntensity = 4.0f;

    // Distance within which a surface can hide the ambient light of a point, in meters, between kMinRadius
    // and kMaxRadius.
    f32 radius = 0.5f;
    // Exponent of the result, between 0 (no occlusion) and kMaxIntensity: 1 is the computed value.
    f32 intensity = 1.0f;
    // High at half resolution costs half as much as Medium at full resolution, and is nearer to Ultra
    // (measured on the Radeon 610M at 1920 x 1080 on 16 December 2026).
    AmbientOcclusionQuality quality = AmbientOcclusionQuality::High;
    // Computes it for one pixel in four, those of the surface that covers most of each block of 2 x 2 pixels;
    // the upsampling brings it back to the full resolution, following the edges of the objects. Details
    // thinner than two pixels, such as the gap between two doors, keep only the occlusion of the surface
    // around them.
    bool halfResolution = true;
    // The pass "Lighting" gives back to the occluded surfaces the light that bounces among those around them:
    // light materials get lighter corners. For the occlusion of the maps too.
    bool multipleBounces = true;
};

// How the pass "Lighting" reads the shadow map: each sample compares the depth with the 2 x 2 texels around
// it, which softens the edge of the shadow over about one texel.
enum class ShadowFilter : u8
{
    Pcf3x3, // 9 samples one texel apart: an edge about three texels wide, soft
    Single, // 1 sample: cheaper, an edge one texel wide, for the weakest GPUs
};

// Every ShadowFilter, in the order of the enum: for menus and for parsing.
inline constexpr std::array kShadowFilters = {ShadowFilter::Pcf3x3, ShadowFilter::Single};

// "PCF 3x3", "Single".
[[nodiscard]] std::string_view toString(ShadowFilter filter);

// The filter whose toString is `name`, ignoring case and with a hyphen in place of a space; nullopt for any
// other text.
[[nodiscard]] std::optional<ShadowFilter> shadowFilterFromString(std::string_view name);

// The shadow of the spot light that casts it (RenderLight::castsShadow): the pass "Shadow" draws the depth
// of the scene seen from the light, and the pass "Lighting" compares the points of the image with it. Its
// switch is the one of the pass "Shadow" (RenderSettings::isPassEnabled): turned off, the light lights
// everything it reaches. Values outside their ranges are brought back into them.
struct ShadowSettings
{
    // The sides the shadow map can have, in texels.
    static constexpr std::array<u32, 3> kResolutions = {512, 1024, 2048};
    // Largest value of each bias.
    static constexpr f32 kMaxDepthBias = 100000.0f;
    static constexpr f32 kMaxSlopeBias = 10.0f;
    static constexpr f32 kMaxNormalOffset = 10.0f;

    // The side of the shadow map, one of kResolutions: the nearest one is used. More texels give sharper
    // shadows, at a cost in memory (4 bytes a texel) and in the time of the pass "Shadow".
    u32 resolution = 2048;
    ShadowFilter filter = ShadowFilter::Pcf3x3;
    // The three remedies against acne, the false shadows a surface casts on itself, each from 0 to its
    // maximum. Too much of them detaches the shadows from the objects that cast them (peter panning).
    // Moves the depths of the shadow map away from the light, in steps of its 32-bit floats: as a fraction of
    // the distance, about depthBias / 8 million.
    f32 depthBias = 2000.0f;
    // Moves them away more where a surface is seen at a grazing angle from the light, times the slope of
    // its depth.
    f32 slopeBias = 2.0f;
    // Moves the points of the image toward the light along their normal, in texels of the shadow map at
    // their distance.
    f32 normalOffset = 1.5f;

    // The side of the shadow map: the value of kResolutions nearest to `resolution`.
    [[nodiscard]] u32 side() const;
};

// Where the exposure of the frame comes from: how much of the light of the scene the image takes in. It is an
// exposure value, EV100, the unit of photographers at ISO 100: a higher one is for a brighter scene, and one
// more halves the brightness of the image.
enum class ExposureMode : u8
{
    Automatic, // measured on the frame, as a light meter does, and adapted over time (ExposurePass)
    Camera,    // RenderCamera::ev100: the aperture, the shutter time and the ISO of the program's camera
    Manual,    // ExposureSettings::ev100
};

// Every ExposureMode, in the order of the enum: for menus and for parsing.
inline constexpr std::array kExposureModes = {ExposureMode::Automatic, ExposureMode::Camera,
                                              ExposureMode::Manual};

// "Automatic", "Camera", "Manual".
[[nodiscard]] std::string_view toString(ExposureMode mode);

// The exposure of the frame. Values outside their ranges are brought back into them.
struct ExposureSettings
{
    // Range of every exposure value, in EV100, and of what Automatic can measure: an average luminance from
    // 0.0008 cd/m², a room lit by the moon, to 40 000, snow in the sun.
    static constexpr f32 kMinEv100 = -8.0f;
    static constexpr f32 kMaxEv100 = 17.5f;
    // Largest compensation, in EV, up or down.
    static constexpr f32 kMaxCompensation = 8.0f;
    // Largest speed of the adaptation, in 1/s.
    static constexpr f32 kMaxSpeed = 20.0f;

    ExposureMode mode = ExposureMode::Automatic;
    // For Manual. 6 is a room in the evening, with the lamps on.
    f32 ev100 = 6.0f;
    // Added to the brightness of the image in every mode, in EV: 1 doubles it.
    f32 compensation = 0.0f;

    // The others are for Automatic. The exposure value stays between these two: below the first, what is dark
    // stays dark.
    f32 minEv100 = 0.0f;
    f32 maxEv100 = 16.0f;
    // The average leaves out this part of the pixels, from the darkest (0.1 is a tenth of them), and those
    // beyond the second, the brightest: a lamp in the image does not darken the rest.
    f32 lowPercentile = 0.1f;
    f32 highPercentile = 0.9f;
    // How fast the exposure follows the scene: a speed v covers the fraction 1 - exp(-v t) of the way in t
    // seconds. Toward a brighter scene it is faster than toward a darker one, as for the eye.
    f32 speedToLight = 3.0f;
    f32 speedToDark = 1.0f;
};

// How the pass "Tonemap" brings the exposed colors, which have no upper limit, to the ones the screen can
// show.
enum class Tonemapper : u8
{
    PbrNeutral, // Khronos PBR Neutral: the materials keep their colors, only the highlights are compressed
    Aces,       // ACES, in the approximation of Stephen Hill: the look of film, with more contrast
    None,       // no curve: everything above white is cut
};

// Every Tonemapper, in the order of the enum: for menus and for parsing.
inline constexpr std::array kTonemappers = {Tonemapper::PbrNeutral, Tonemapper::Aces, Tonemapper::None};

// "PBR Neutral", "ACES", "None".
[[nodiscard]] std::string_view toString(Tonemapper tonemapper);
// The tonemapper whose toString is `name`, ignoring case and with a hyphen in place of a space, as on a
// command line ("pbr-neutral"); nullopt for any other text.
[[nodiscard]] std::optional<Tonemapper> tonemapperFromString(std::string_view name);

// How the frame smooths the jagged edges of what it draws.
enum class AntiAliasing : u8
{
    None, // one sample per pixel and no filter: for debugging and for the tests that compare exact pixels
    Taa,  // the temporal antialiasing (TaaPass): every frame a different point of each pixel, blended over
          // time
    // Multisampling: the G-buffer has MsaaSettings::samples samples per pixel, and the pass "Lighting"
    // computes each sample of the pixels on the edges. Sharp edges without history or trails, for memory and
    // bandwidth; without jitter and velocity.
    Msaa,
    // A filter over the finished image (FxaaPass): the cheapest, without history or trails, but it only
    // guesses what was between the pixels: thin lines stay broken, and crawl when the camera moves.
    Fxaa,
    // A filter that recognizes the shape of the edges (SmaaPass): sharper than FXAA, for some more work, with
    // the same limits.
    Smaa,
    // AMD FidelityFX Super Resolution 3.1 (Fsr3Upscaler): as Taa, over time, but made to start from fewer
    // pixels than those of the output (RenderSettings::resolutionScale): sharper than Taa there, for more
    // work and memory.
    Fsr3,
    // Snapdragon Game Super Resolution 2 (Sgsr2Upscaler): as Fsr3, for the GPUs where that costs too much.
    Sgsr2,
};

// Every AntiAliasing, in the order of the enum: for menus and for parsing.
inline constexpr std::array kAntiAliasings = {AntiAliasing::None, AntiAliasing::Taa,  AntiAliasing::Msaa,
                                              AntiAliasing::Fxaa, AntiAliasing::Smaa, AntiAliasing::Fsr3,
                                              AntiAliasing::Sgsr2};

// "None", "TAA", "MSAA", "FXAA", "SMAA", "FSR3", "SGSR2".
[[nodiscard]] std::string_view toString(AntiAliasing antiAliasing);
// The antialiasing whose toString is `name`, ignoring case ("taa"); nullopt for any other text.
[[nodiscard]] std::optional<AntiAliasing> antiAliasingFromString(std::string_view name);

// Whether `antiAliasing` blends the frames over time (an Upscaler), and brings a 3D image smaller than the
// output to its size.
[[nodiscard]] constexpr bool isTemporal(AntiAliasing antiAliasing)
{
    return antiAliasing == AntiAliasing::Taa || antiAliasing == AntiAliasing::Fsr3 ||
           antiAliasing == AntiAliasing::Sgsr2;
}

// The settings of the multisampling (AntiAliasing::Msaa).
struct MsaaSettings
{
    static constexpr u32 kDefaultSamples = 4;
    // The samples per pixel one can ask for.
    static constexpr std::array<u32, 3> kSampleCounts = {2, 4, 8};

    // Samples per pixel, one of kSampleCounts. The renderer uses the nearest count that the GPU supports for
    // every target of the G-buffer (msaaSampleCounts and nearestSampleCount in GBufferPass.h), with a warning
    // in the log.
    u32 samples = kDefaultSamples;
    // The pass "Lighting" computes every sample of every pixel, not only of those on the edges: the image is
    // the same, the cost the worst case. For the tests and the measurements.
    bool everySample = false;
};

// The settings of the lists of the lights (LightClustersPass).
struct LightClusterSettings
{
    static constexpr u32 kMinLights = 4;
    static constexpr u32 kMaxLights = 256;

    // The most point and spot lights that a cluster holds, between kMinLights and kMaxLights: where more of
    // them overlap, those beyond do not light, and the log says it. Each one takes 14 KiB of video memory.
    u32 maxLights = 64;
};

// The 3D image gets smaller when the GPU does not keep up, and larger again when it does
// (render::DynamicResolution): what changes is how sharp the image is, and not how smoothly it moves. A value
// outside its range is brought back into it.
struct DynamicResolutionSettings
{
    static constexpr f32 kMinScale = 0.5f;
    static constexpr f32 kMinFrameRate = 20.0f;
    static constexpr f32 kMaxFrameRate = 360.0f;

    // It works up to RenderSettings::resolutionScale: with a value above 1, which asks for supersampling, it
    // stays off, as it does while a view of the G-buffer is shown.
    bool enabled = true;
    // How far down it goes, as a fraction of each side of the output, between kMinScale and 1.
    f32 minScale = kMinScale;
    // The frames per second that the GPU should be able to draw, between kMinFrameRate and kMaxFrameRate.
    f32 targetFrameRate = 60.0f;
    // To look at one scale and to test it: 0, or the scale in place of the one that the times ask for.
    f32 forcedScale = 0.0f;
};

// The settings of the temporal antialiasing (AntiAliasing::Taa). A value outside its range is brought back
// into it.
struct TaaSettings
{
    static constexpr f32 kMaxSharpness = 1.0f;

    // How much the pass "Tonemap" sharpens the image the TAA has blended, from 0 (not at all) to
    // kMaxSharpness: it gives back some of the detail that blending the frames softens.
    f32 sharpness = 0.25f;
};

// How much work FXAA does for each edge: the contrast from which a pixel is on one, and how far it looks for
// its ends. Where the edges are nearly horizontal or vertical the ends are far apart.
enum class FxaaQuality : u8
{
    Low,    // only strong edges, and the ends up to 20 pixels away in 5 steps
    Medium, // 8 steps
    High,   // the fainter edges too, in 12 steps that skip nothing of the first 5 pixels
};

// Every FxaaQuality, in the order of the enum: for menus.
inline constexpr std::array kFxaaQualities = {FxaaQuality::Low, FxaaQuality::Medium, FxaaQuality::High};

// "Low", "Medium", "High".
[[nodiscard]] std::string_view toString(FxaaQuality quality);

// The settings of FXAA (AntiAliasing::Fxaa).
struct FxaaSettings
{
    FxaaQuality quality = FxaaQuality::High;
};

// How much work SMAA does: the presets of its authors.
enum class SmaaQuality : u8
{
    Low,    // strong edges, and their ends up to 8 pixels away
    Medium, // fainter edges, up to 16
    High,   // up to 32, and the diagonals and the corners too
    Ultra,  // the faintest edges, up to 64
};

// Every SmaaQuality, in the order of the enum: for menus.
inline constexpr std::array kSmaaQualities = {SmaaQuality::Low, SmaaQuality::Medium, SmaaQuality::High,
                                              SmaaQuality::Ultra};

// "Low", "Medium", "High", "Ultra".
[[nodiscard]] std::string_view toString(SmaaQuality quality);

// The settings of SMAA (AntiAliasing::Smaa).
struct SmaaSettings
{
    SmaaQuality quality = SmaaQuality::High;
};

// How the CPU records the passes with many draws; the image does not change. The program that executes the
// graph passes them on (GraphRecording in RenderGraph.h).
struct RecordingSettings
{
    static constexpr u32 kMaxMinDrawsPerPart = 100000;
    // Splits their draws between the threads of the job system. Off, one thread records them all.
    bool parallel = true;
    // The fewest draws given to a thread, between 1 and kMaxMinDrawsPerPart: a pass with less than twice as
    // many is recorded by one thread. Measured on a CPU with 4 cores: below 1000 draws waking the others
    // costs as much as it saves (Docs/Moduli/render.md).
    u32 minDrawsPerPart = 512;
};

// A pass that can be turned off (RenderSettings::declarePass).
struct PassSwitch
{
    std::string name;
    bool enabled = true;
};

// The renderer's quality and debug settings: plain data that the debug panel (DebugPanel) changes and the
// code building the frame reads. Vsync, anisotropy and the frame-rate limit are the device's:
// applyDeviceSettings passes them.
struct RenderSettings
{
    // Smallest resolutionScale: a quarter of each side, a sixteenth of the pixels.
    static constexpr f32 kMinResolutionScale = 0.25f;
    // And largest: twice each side, 4 pixels of the 3D image for each one of the output.
    static constexpr f32 kMaxResolutionScale = 2.0f;
    // Range of customFrameRate, in frames per second.
    static constexpr u32 kMinFrameRate = 10;
    static constexpr u32 kMaxFrameRate = 1000;
    // Range of depthViewRange, in meters.
    static constexpr f32 kMinDepthViewRange = 1.0f;
    static constexpr f32 kMaxDepthViewRange = 1000.0f;
    // Range of maxDetailError, in pixels.
    static constexpr f32 kMinDetailError = 0.1f;
    static constexpr f32 kMaxDetailError = 50.0f;
    // The values of textureMaxSize: the last is the largest side of a cooked texture.
    static constexpr std::array<u32, 4> kTextureSizes = {256, 512, 1024, 2048};
    // Largest textureBudgetMiB.
    static constexpr u32 kMaxTextureBudgetMiB = 65536;
    // Largest uploadMiBPerFrame.
    static constexpr u32 kMaxUploadMiBPerFrame = 256;
    // Largest ambientLuminance, in cd/m²: a bright overcast sky.
    static constexpr f32 kMaxAmbientLuminance = 10000.0f;
    // Largest emissiveScale.
    static constexpr f32 kMaxEmissiveScale = 10000.0f;

    bool vsync = true; // rhi::Device::setVsync
    // Less time between the input and the image (rhi::Device::setLowLatency).
    bool lowLatency = true;
    u32 anisotropy = 8; // rhi::Device::setAnisotropy: 1 turns it off, the GPU's limit caps it
    // Largest side of the textures, in pixels, one of kTextureSizes: the levels larger than this are left on
    // the disk. Each step down takes a quarter of the video memory, for the GPUs that have little. It is
    // up to the program that loads the files, which gives them to GpuAssets: when the size changes, it can
    // load the images again and put them in place of those that are there (GpuAssets::addImage).
    u32 textureMaxSize = kTextureSizes.back();
    // Keeps on the GPU only the levels of the textures that the image needs, and reads the others when the
    // camera comes near (game::TextureStreamer). Off: all of them. It too is up to the program that loads
    // the files.
    bool textureStreaming = true;
    // The video memory for those textures, in MiB: past it everything loses a level, and then another. 0:
    // what the GPU has, less what the rest of the engine takes and some room.
    u32 textureBudgetMiB = 0;
    // The most MiB that each frame copies to the GPU while a scene loads
    // (rhi::Device::setUploadBytesPerFrame): more makes the loading shorter and its frames longer.
    u32 uploadMiBPerFrame = 8;
    // Off by default, so that without vsync the frame rate shows what the machine can do. With vsync off and
    // Display, frames follow the display even where the window system slows vsync down, as KWin does on a
    // display that is being captured (ARCHITECTURE.md §9).
    FrameRateLimit frameRateLimit = FrameRateLimit::Off;
    // Frames per second for FrameRateLimit::Custom, clamped between kMinFrameRate and kMaxFrameRate.
    u32 customFrameRate = 60;
    // Fraction of each side of the output at which the 3D image is drawn, between kMinResolutionScale and
    // kMaxResolutionScale (sceneExtent). Below 1 the GPU shades fewer pixels and the image is stretched over
    // the output. Above 1 it shades more, and the pass "Tonemap" averages them: it is supersampling, or SSAA,
    // the best image and the most expensive, which goes together with every value of antiAliasing.
    f32 resolutionScale = 1.0f;
    DynamicResolutionSettings dynamicResolution;
    // The passes that can be turned off, in the order they were declared.
    std::vector<PassSwitch> passes;
    // Leaves out the parts of the meshes that are all outside the camera's view. The image is the same
    // without: turning it off measures what it saves.
    bool frustumCulling = true;
    // Stops the frustum of the culling where the camera is, while the camera goes on: from outside, one sees
    // what is left of the scene. The levels of detail stay those chosen from there too.
    bool freezeCulling = false;
    // Draws each part of a mesh with the simplest of its levels of detail (assets::MeshPart::lods) that puts
    // its surface less than maxDetailError pixels away from where it should be, in the image and in the
    // shadow map. Off, every part has all of its triangles: turning it off measures what it saves. Only the
    // meshes made by kay-cook have levels.
    bool levelsOfDetail = true;
    // Between kMinDetailError and kMaxDetailError, in pixels of the 3D image. Large values make the levels
    // easy to see, to check them.
    f32 maxDetailError = 1.0f;
    // How the frame smooths the jagged edges. The TAA is the default; while a view of the G-buffer is shown
    // only the MSAA stays.
    AntiAliasing antiAliasing = AntiAliasing::Taa;
    TaaSettings taa;
    MsaaSettings msaa;
    FxaaSettings fxaa;
    SmaaSettings smaa;
    // Moves the projection by a fraction of a pixel every frame (jitterOffset in FrameConstantsBuffer.h) and
    // computes the velocity, even without the TAA, which does both by itself: without it the image shakes,
    // and the tests use it to see the frames the TAA blends. Ignored while a view of the G-buffer is shown,
    // which stays still.
    bool jitter = false;
    // What the frame shows: its image, a target of the G-buffer or the ambient occlusion.
    GBufferView gbufferView = GBufferView::Final;
    // Distance shown white by GBufferView::Depth, in meters, between kMinDepthViewRange and
    // kMaxDepthViewRange.
    f32 depthViewRange = 20.0f;
    // Luminance of the uniform ambient light that the pass "Lighting" adds, in cd/m², the same from every
    // direction, between 0 and kMaxAmbientLuminance: a stand-in for the light that bounces around a room,
    // until the lightmaps and the probes of v0.3. The default is about what the lamps of a living room leave
    // on its walls in the evening: much more would hide the pools of light around them.
    f32 ambientLuminance = 5.0f;
    // What has a lightmap gets its light in place of the uniform ambient one, and the lights that are all in
    // the lightmaps (assets::BakeMode::Baked) are left out of the frame. Off, or without lightmaps, those
    // lights shine as the others: the image is the one of a level that has never been through kay-bake.
    bool lightmaps = true;
    // In the frames that show lightmaps, what has none gets the light of the probes around it
    // (RenderView::ambientLights) in place of the uniform ambient one. Off, it does not even have the lights
    // that are all in the lightmaps: to see what the probes do.
    bool lightProbes = true;
    // In the same frames, a shiny surface near a reflection probe (GpuReflections) reflects what the room
    // looks like from there, in place of the same light from every direction. Off, metals and glass look
    // dull.
    bool reflectionProbes = true;
    AmbientOcclusionSettings ambientOcclusion;
    ShadowSettings shadow;
    LightClusterSettings lightClusters;
    // Multiplies the light that the materials emit, between 0 and kMaxEmissiveScale. At 1, the default, an
    // emissive color of 1 is 1 cd/m², the unit of glTF. Many files are made for programs without an exposure,
    // where 1 is the white of the screen: next to lamps in candela their lights look off, and need more.
    f32 emissiveScale = 1.0f;
    ExposureSettings exposure;
    Tonemapper tonemapper = Tonemapper::PbrNeutral;
    // Adds to the final image a noise of half a step of its 8 bits, too weak to be seen, that turns the bands
    // of dark gradients into a grain.
    bool dithering = true;
    RecordingSettings recording;

    // Adds a pass that can be turned off, switched on. A name already declared keeps its state.
    void declarePass(std::string_view name);
    // False only for a declared pass that has been turned off: a pass never declared is always on.
    [[nodiscard]] bool isPassEnabled(std::string_view name) const;
    // Turns a declared pass on or off; a name never declared is a programming error (assert).
    void setPassEnabled(std::string_view name, bool enabled);

    // Size of the 3D image for an output of `output` pixels: each side times resolutionScale (clamped between
    // kMinResolutionScale and kMaxResolutionScale), rounded, and at least 1 pixel.
    [[nodiscard]] platform::Extent2D sceneExtent(platform::Extent2D output) const;

    // Whether the size of the 3D image changes from frame to frame: then it is sceneExtent at most
    // (Renderer::imageSize gives that of the last frame).
    [[nodiscard]] bool hasDynamicResolution() const;

    // The frame-rate limit for rhi::Device::setFrameRateLimit, in frames per second; 0 for none.
    // `displayRefreshRate` is platform::Window::displayRefreshRate: 0 when unknown, and then Display gives no
    // limit.
    [[nodiscard]] f64 frameRateLimitFor(f32 displayRefreshRate) const;
};

// Passes vsync, anisotropy and the frame-rate limit to `device`; `displayRefreshRate` is the window's
// (platform::Window::displayRefreshRate), for FrameRateLimit::Display. It changes nothing when they already
// match, so call it at every iteration of the frame loop, before beginFrame. A change of vsync takes effect
// at that beginFrame, a new limit at the next wait; a change of anisotropy waits for the GPU to finish
// (rhi::Device::setAnisotropy).
void applyDeviceSettings(rhi::Device& device, const RenderSettings& settings, f32 displayRefreshRate);

} // namespace kay::render
