// SPDX-License-Identifier: MIT
#include "kay/render/RenderSettings.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <optional>
#include <string_view>

#include "kay/core/Assert.h"
#include "kay/rhi/Device.h"

namespace kay::render
{
namespace
{

// The value of `values` whose toString is `name`, ignoring case and with a hyphen in place of a space.
template <typename Values>
[[nodiscard]] auto fromString(const Values& values, std::string_view name)
    -> std::optional<typename Values::value_type>
{
    const auto folded = [](char c)
    {
        return c == ' ' ? '-' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    };
    for (const auto value : values)
    {
        const std::string_view candidate = toString(value);
        if (std::equal(candidate.begin(), candidate.end(), name.begin(), name.end(),
                       [&folded](char a, char b) { return folded(a) == folded(b); }))
        {
            return value;
        }
    }
    return std::nullopt;
}

} // namespace

std::string_view toString(FrameRateLimit limit)
{
    switch (limit)
    {
        case FrameRateLimit::Off:
            return "Off";
        case FrameRateLimit::Display:
            return "Display";
        case FrameRateLimit::Custom:
            return "Custom";
    }
    KAY_UNREACHABLE();
    return "Unknown";
}

std::string_view toString(GBufferView view)
{
    switch (view)
    {
        case GBufferView::Final:
            return "Final";
        case GBufferView::Albedo:
            return "Albedo";
        case GBufferView::MapOcclusion:
            return "Map occlusion";
        case GBufferView::AmbientOcclusion:
            return "Ambient occlusion";
        case GBufferView::Normal:
            return "Normal";
        case GBufferView::Roughness:
            return "Roughness";
        case GBufferView::Metallic:
            return "Metallic";
        case GBufferView::Depth:
            return "Depth";
        case GBufferView::ShadowMap:
            return "Shadow map";
        case GBufferView::Velocity:
            return "Velocity";
        case GBufferView::MsaaEdges:
            return "MSAA edges";
        case GBufferView::LightCount:
            return "Light count";
        case GBufferView::LightmapUv:
            return "Lightmap UV";
        case GBufferView::Lightmap:
            return "Lightmap";
    }
    KAY_UNREACHABLE();
    return "Unknown";
}

std::optional<GBufferView> gbufferViewFromString(std::string_view name)
{
    return fromString(kGBufferViews, name);
}

std::string_view toString(ShadowFilter filter)
{
    switch (filter)
    {
        case ShadowFilter::Pcf3x3:
            return "PCF 3x3";
        case ShadowFilter::Single:
            return "Single";
    }
    KAY_UNREACHABLE();
    return "Unknown";
}

std::optional<ShadowFilter> shadowFilterFromString(std::string_view name)
{
    return fromString(kShadowFilters, name);
}

u32 ShadowSettings::side() const
{
    const auto distance = [this](u32 candidate)
    {
        return candidate > resolution ? candidate - resolution : resolution - candidate;
    };
    u32 nearest = kResolutions[0];
    for (const u32 candidate : kResolutions)
    {
        if (distance(candidate) < distance(nearest))
        {
            nearest = candidate;
        }
    }
    return nearest;
}

std::string_view toString(AmbientOcclusionQuality quality)
{
    switch (quality)
    {
        case AmbientOcclusionQuality::Low:
            return "Low";
        case AmbientOcclusionQuality::Medium:
            return "Medium";
        case AmbientOcclusionQuality::High:
            return "High";
        case AmbientOcclusionQuality::Ultra:
            return "Ultra";
    }
    KAY_UNREACHABLE();
    return "Unknown";
}

std::optional<AmbientOcclusionQuality> ambientOcclusionQualityFromString(std::string_view name)
{
    return fromString(kAmbientOcclusionQualities, name);
}

std::string_view toString(ExposureMode mode)
{
    switch (mode)
    {
        case ExposureMode::Automatic:
            return "Automatic";
        case ExposureMode::Camera:
            return "Camera";
        case ExposureMode::Manual:
            return "Manual";
    }
    KAY_UNREACHABLE();
    return "Unknown";
}

std::string_view toString(Tonemapper tonemapper)
{
    switch (tonemapper)
    {
        case Tonemapper::PbrNeutral:
            return "PBR Neutral";
        case Tonemapper::Aces:
            return "ACES";
        case Tonemapper::None:
            return "None";
    }
    KAY_UNREACHABLE();
    return "Unknown";
}

std::optional<Tonemapper> tonemapperFromString(std::string_view name)
{
    return fromString(kTonemappers, name);
}

std::string_view toString(AntiAliasing antiAliasing)
{
    switch (antiAliasing)
    {
        case AntiAliasing::None:
            return "None";
        case AntiAliasing::Taa:
            return "TAA";
        case AntiAliasing::Msaa:
            return "MSAA";
        case AntiAliasing::Fxaa:
            return "FXAA";
        case AntiAliasing::Smaa:
            return "SMAA";
        case AntiAliasing::Fsr3:
            return "FSR3";
        case AntiAliasing::Sgsr2:
            return "SGSR2";
    }
    KAY_UNREACHABLE();
    return "Unknown";
}

std::string_view toString(FxaaQuality quality)
{
    switch (quality)
    {
        case FxaaQuality::Low:
            return "Low";
        case FxaaQuality::Medium:
            return "Medium";
        case FxaaQuality::High:
            return "High";
    }
    KAY_UNREACHABLE();
    return "Unknown";
}

std::string_view toString(SmaaQuality quality)
{
    switch (quality)
    {
        case SmaaQuality::Low:
            return "Low";
        case SmaaQuality::Medium:
            return "Medium";
        case SmaaQuality::High:
            return "High";
        case SmaaQuality::Ultra:
            return "Ultra";
    }
    KAY_UNREACHABLE();
    return "Unknown";
}

std::optional<AntiAliasing> antiAliasingFromString(std::string_view name)
{
    return fromString(kAntiAliasings, name);
}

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
    const f32 scale = resolutionScale >= kMinResolutionScale ? std::min(resolutionScale, kMaxResolutionScale)
                                                             : kMinResolutionScale;
    const auto scaled = [scale](u32 side)
    {
        return std::max(1u, static_cast<u32>(std::lround(static_cast<f32>(side) * scale)));
    };
    return {scaled(output.width), scaled(output.height)};
}

bool RenderSettings::hasDynamicResolution() const
{
    return dynamicResolution.enabled && resolutionScale <= 1.0f && gbufferView == GBufferView::Final;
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
    device.setLowLatency(settings.lowLatency);
    device.setAnisotropy(settings.anisotropy);
    device.setUploadBytesPerFrame(u64{settings.uploadMiBPerFrame} * 1024 * 1024);
    device.setFrameRateLimit(settings.frameRateLimitFor(displayRefreshRate));
}

} // namespace kay::render
