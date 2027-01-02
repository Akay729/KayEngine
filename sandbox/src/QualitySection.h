// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <optional>
#include <string_view>

#include "kay/game/QualityControl.h"
#include "kay/platform/Window.h"
#include "kay/render/QualityPresets.h"
#include "kay/rhi/Device.h"

namespace kay::sandbox
{

// What somebody has asked of the section "Quality".
struct QualityRequest
{
    std::optional<render::Quality> quality; // this preset
    bool automatic = false;                 // the one for the GPU
};

// The section "Quality" of the panel, in the current ImGui window: the preset in use, and the others to
// choose from.
[[nodiscard]] QualityRequest drawQualitySection(const game::QualityControl& quality);
// While the presets are tried, a window that says so, in the middle of the screen.
void drawQualityMeasure();

// Puts the last measure of `quality` into the list of the GPUs of the sources, `content`/settings/gpus.json,
// for the players with the same GPU. False (logged) when it cannot.
[[nodiscard]] bool addToGpuList(const std::filesystem::path& content, const rhi::GpuInfo& gpu,
                                const game::QualityControl& quality, std::string_view scene,
                                platform::Extent2D size);

} // namespace kay::sandbox
