// SPDX-License-Identifier: MIT
#include "kay/render/RenderSettings.h"

#include <algorithm>
#include <cmath>
#include <string_view>

#include "kay/core/Assert.h"
#include "kay/rhi/Device.h"

namespace kay::render
{

void RenderSettings::declarePass(std::string_view name)
{
    const bool declared = std::any_of(passes.begin(), passes.end(),
                                      [name](const PassSwitch& pass) { return pass.name == name; });
    if (!declared)
    {
        passes.push_back({std::string(name), true});
    }
}

bool RenderSettings::isPassEnabled(std::string_view name) const
{
    const auto found = std::find_if(passes.begin(), passes.end(),
                                    [name](const PassSwitch& pass) { return pass.name == name; });
    return found == passes.end() || found->enabled;
}

void RenderSettings::setPassEnabled(std::string_view name, bool enabled)
{
    const auto found = std::find_if(passes.begin(), passes.end(),
                                    [name](const PassSwitch& pass) { return pass.name == name; });
    KAY_ASSERT_MSG(found != passes.end(), "setPassEnabled: pass {} was never declared", name);
    if (found != passes.end())
    {
        found->enabled = enabled;
    }
}

platform::Extent2D RenderSettings::sceneExtent(platform::Extent2D output) const
{
    // Written so that NaN also ends up at the minimum.
    const f32 scale =
        resolutionScale >= kMinResolutionScale ? std::min(resolutionScale, 1.0f) : kMinResolutionScale;
    const auto scaled = [scale](u32 side)
    {
        return std::max(1u, static_cast<u32>(std::lround(static_cast<f32>(side) * scale)));
    };
    return {scaled(output.width), scaled(output.height)};
}

f64 RenderSettings::frameRateLimitFor(f32 displayRefreshRate) const
{
    switch (frameRateLimit)
    {
        case FrameRateLimit::Off:
            return 0.0;
        case FrameRateLimit::Display:
            // NaN fails the comparison too.
            return displayRefreshRate > 0.0f ? static_cast<f64>(displayRefreshRate) : 0.0;
        case FrameRateLimit::Custom:
            return static_cast<f64>(std::clamp(customFrameRate, kMinFrameRate, kMaxFrameRate));
    }
    KAY_UNREACHABLE();
    return 0.0;
}

void applyDeviceSettings(rhi::Device& device, const RenderSettings& settings, f32 displayRefreshRate)
{
    device.setVsync(settings.vsync);
    device.setAnisotropy(settings.anisotropy);
    device.setFrameRateLimit(settings.frameRateLimitFor(displayRefreshRate));
}

} // namespace kay::render
