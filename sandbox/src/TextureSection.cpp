// SPDX-License-Identifier: MIT
#include "TextureSection.h"

#include <algorithm>

#include <imgui.h>

#include "kay/core/Types.h"
#include "kay/render/TextureResidency.h"

namespace kay::sandbox
{

void drawTexturesSection(const game::TextureStreamer* textures, render::RenderSettings& settings)
{
    if (!ImGui::CollapsingHeader("Textures"))
    {
        return;
    }
    if (textures == nullptr)
    {
        ImGui::TextUnformatted("The scene came whole: nothing is streamed");
        return;
    }
    ImGui::Checkbox("Stream the textures", &settings.textureStreaming);
    ImGui::SetItemTooltip("Keeps on the GPU only the levels that the image needs. Off: all of them.");
    ImGui::BeginDisabled(!settings.textureStreaming);
    int budget = static_cast<int>(settings.textureBudgetMiB);
    if (ImGui::InputInt("Budget (MiB)", &budget, 16, 128))
    {
        settings.textureBudgetMiB = static_cast<u32>(
            std::clamp(budget, 0, static_cast<int>(render::RenderSettings::kMaxTextureBudgetMiB)));
    }
    ImGui::SetItemTooltip("0: what the GPU has, less what the rest of the engine takes and some room.");
    ImGui::EndDisabled();

    const render::TextureResidencyStats stats = textures->stats();
    const auto toMiB = [](u64 bytes)
    {
        return static_cast<f64>(bytes) / (1024.0 * 1024.0);
    };
    ImGui::Text("%u textures: %.1f MiB on the GPU", stats.textures, toMiB(stats.residentBytes));
    if (settings.textureStreaming)
    {
        ImGui::Text("The image needs %.1f MiB, of %.0f", toMiB(stats.wantedBytes), toMiB(stats.budgetBytes));
    }
    ImGui::Text("Loading %u, blurred %u", stats.loading, stats.blurred);
    if (stats.bias > 0)
    {
        ImGui::Text("The budget is short: up to %u level%s less for each", stats.bias,
                    stats.bias > 1 ? "s" : "");
    }
}

} // namespace kay::sandbox
