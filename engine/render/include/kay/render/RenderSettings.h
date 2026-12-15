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

// What the frame shows: its final image or, to inspect what the passes before "Lighting" wrote, a target of
// the G-buffer or the ambient occlusion, as GBufferViewPass draws it. The same names work on the command line
// (gbufferViewFromString).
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
};

// Every GBufferView, in the order of the enum: for menus and for parsing.
inline constexpr std::array kGBufferViews = {
    GBufferView::Final,  GBufferView::Albedo,    GBufferView::MapOcclusion, GBufferView::AmbientOcclusion,
    GBufferView::Normal, GBufferView::Roughness, GBufferView::Metallic,     GBufferView::Depth};

// "Final", "Albedo", "Map occlusion", "Ambient occlusion", "Normal", "Roughness", "Metallic", "Depth".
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
    AmbientOcclusionQuality quality = AmbientOcclusionQuality::Medium;
    // Computes it for one pixel in four; the filter brings it back to the full resolution, following the
    // edges of the objects. Thin objects can lose their own.
    bool halfResolution = false;
    // The pass "Lighting" gives back to the occluded surfaces the light that bounces among those around them:
    // light materials get lighter corners. For the occlusion of the maps too.
    bool multipleBounces = true;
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
    // Range of customFrameRate, in frames per second.
    static constexpr u32 kMinFrameRate = 10;
    static constexpr u32 kMaxFrameRate = 1000;
    // Range of depthViewRange, in meters.
    static constexpr f32 kMinDepthViewRange = 1.0f;
    static constexpr f32 kMaxDepthViewRange = 1000.0f;
    // Largest ambientLuminance, in cd/m²: a bright overcast sky.
    static constexpr f32 kMaxAmbientLuminance = 10000.0f;

    bool vsync = true;  // rhi::Device::setVsync
    u32 anisotropy = 8; // rhi::Device::setAnisotropy: 1 turns it off, the GPU's limit caps it
    // Off by default, so that without vsync the frame rate shows what the machine can do. With vsync off and
    // Display, frames follow the display even where the window system slows vsync down, as KWin does on a
    // display that is being captured (ARCHITECTURE.md §9).
    FrameRateLimit frameRateLimit = FrameRateLimit::Off;
    // Frames per second for FrameRateLimit::Custom, clamped between kMinFrameRate and kMaxFrameRate.
    u32 customFrameRate = 60;
    // Fraction of each side of the output at which the 3D image is drawn, between kMinResolutionScale and 1
    // (sceneExtent). Below 1 the GPU shades fewer pixels and the image is stretched over the output.
    f32 resolutionScale = 1.0f;
    // The passes that can be turned off, in the order they were declared.
    std::vector<PassSwitch> passes;
    // What the frame shows: its image, a target of the G-buffer or the ambient occlusion.
    GBufferView gbufferView = GBufferView::Final;
    // Distance shown white by GBufferView::Depth, in meters, between kMinDepthViewRange and
    // kMaxDepthViewRange.
    f32 depthViewRange = 20.0f;
    // Luminance of the uniform ambient light that the pass "Lighting" adds, in cd/m², the same from every
    // direction, between 0 and kMaxAmbientLuminance: a stand-in for the light that bounces around a room,
    // until the lightmaps and the probes of v0.3. Until the exposure of M5.4, hdr reaches the screen as it
    // is, 1 being white: the default suits that.
    f32 ambientLuminance = 0.25f;
    AmbientOcclusionSettings ambientOcclusion;

    // Adds a pass that can be turned off, switched on. A name already declared keeps its state.
    void declarePass(std::string_view name);
    // False only for a declared pass that has been turned off: a pass never declared is always on.
    [[nodiscard]] bool isPassEnabled(std::string_view name) const;
    // Turns a declared pass on or off; a name never declared is a programming error (assert).
    void setPassEnabled(std::string_view name, bool enabled);

    // Size of the 3D image for an output of `output` pixels: each side times resolutionScale (clamped between
    // kMinResolutionScale and 1), rounded, and at least 1 pixel.
    [[nodiscard]] platform::Extent2D sceneExtent(platform::Extent2D output) const;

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
