// SPDX-License-Identifier: MIT
#pragma once

#include "kay/game/TextureStreamer.h"
#include "kay/render/RenderSettings.h"

namespace kay::sandbox
{

// The section "Textures" of the panel, in the current ImGui window: what the textures of the scene take on
// the GPU, and the settings that decide it. `textures` is nullptr for a scene that is all there from the
// start.
void drawTexturesSection(const game::TextureStreamer* textures, render::RenderSettings& settings);

} // namespace kay::sandbox
