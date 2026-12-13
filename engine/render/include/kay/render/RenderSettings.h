// SPDX-License-Identifier: MIT
#pragma once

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

// A pass that can be turned off (RenderSettings::declarePass).
struct PassSwitch
{
    std::string name;
    bool enabled = true;
};

// The renderer's quality and debug settings: plain data that the debug panel (DebugPanel) changes and the
// code building the frame reads. Vsync and anisotropy are the device's: applyDeviceSettings passes them.
struct RenderSettings
{
    // Smallest resolutionScale: a quarter of each side, a sixteenth of the pixels.
    static constexpr f32 kMinResolutionScale = 0.25f;

    bool vsync = true;  // rhi::Device::setVsync
    u32 anisotropy = 8; // rhi::Device::setAnisotropy: 1 turns it off, the GPU's limit caps it
    // Fraction of each side of the output at which the 3D image is drawn, between kMinResolutionScale and 1
    // (sceneExtent). Below 1 the GPU shades fewer pixels and the image is stretched over the output.
    f32 resolutionScale = 1.0f;
    // The passes that can be turned off, in the order they were declared.
    std::vector<PassSwitch> passes;

    // Adds a pass that can be turned off, switched on. A name already declared keeps its state.
    void declarePass(std::string_view name);
    // False only for a declared pass that has been turned off: a pass never declared is always on.
    [[nodiscard]] bool isPassEnabled(std::string_view name) const;
    // Turns a declared pass on or off; a name never declared is a programming error (assert).
    void setPassEnabled(std::string_view name, bool enabled);

    // Size of the 3D image for an output of `output` pixels: each side times resolutionScale (clamped between
    // kMinResolutionScale and 1), rounded, and at least 1 pixel.
    [[nodiscard]] platform::Extent2D sceneExtent(platform::Extent2D output) const;
};

// Passes vsync and anisotropy to `device`. It changes nothing when they already match, so call it at every
// iteration of the frame loop, before beginFrame. A change of vsync takes effect at that beginFrame; a change
// of anisotropy waits for the GPU to finish (rhi::Device::setAnisotropy).
void applyDeviceSettings(rhi::Device& device, const RenderSettings& settings);

} // namespace kay::render
