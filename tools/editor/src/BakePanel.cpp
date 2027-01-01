// SPDX-License-Identifier: MIT
#include "BakePanel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>

#include <imgui.h>

#include "EditorPreferences.h"
#include "LevelBake.h"
#include "kay/render/RenderSettings.h"

namespace kay::editor
{
namespace
{

struct Quality
{
    BakeQuality quality;
    const char* label;
    const char* help;
};
constexpr std::array kQualities{
    Quality{BakeQuality::Preview, "Preview", "16 samples for each texel: where the light goes, with stains"},
    Quality{BakeQuality::Medium, "Medium", "256 samples: a few faint stains on narrow surfaces"},
    Quality{BakeQuality::Final, "Final", "1024 samples: for the game"},
};

struct View
{
    render::GBufferView view;
    const char* label;
};
constexpr std::array kViews{
    View{render::GBufferView::Final, "The level"},
    View{render::GBufferView::Lightmap, "The light of the lightmaps alone"},
    View{render::GBufferView::LightmapUv, "The texels"},
};

void drawQuality(BakeQuality& quality)
{
    const auto current = std::ranges::find(kQualities, quality, &Quality::quality);
    if (!ImGui::BeginCombo("Quality", current->label))
    {
        return;
    }
    for (const Quality& choice : kQualities)
    {
        if (ImGui::Selectable(choice.label, choice.quality == quality))
        {
            quality = choice.quality;
        }
        ImGui::SetItemTooltip("%s", choice.help);
    }
    ImGui::EndCombo();
}

void drawView(render::RenderSettings& settings)
{
    ImGui::Checkbox("In the 3D view", &settings.lightmaps);
    ImGui::SetItemTooltip("Without them the level has the same dim light everywhere");
    const auto current = std::ranges::find(kViews, settings.gbufferView, &View::view);
    if (!ImGui::BeginCombo("Show", current != kViews.end() ? current->label : "Something else"))
    {
        return;
    }
    for (const View& choice : kViews)
    {
        if (ImGui::Selectable(choice.label, choice.view == settings.gbufferView))
        {
            settings.gbufferView = choice.view;
        }
    }
    ImGui::EndCombo();
}

void drawProgress(const LevelBake& bake)
{
    switch (bake.state())
    {
        case LevelBake::State::Idle:
            break;
        case LevelBake::State::Preparing:
            ImGui::TextUnformatted("Preparing the meshes...");
            break;
        case LevelBake::State::Baking:
        {
            const BakeProgress progress = bake.progress().value_or(BakeProgress{});
            // Once the rays are over it takes the noise away, which has no measure.
            const std::string text = !bake.progress()        ? std::string("Starting...")
                                     : progress.done >= 1.0f ? std::string("Removing the noise...")
                                                             : std::format("{:.0f}%, about {:.0f} s left",
                                                                           std::floor(100.0f * progress.done),
                                                                           progress.secondsLeft);
            ImGui::ProgressBar(progress.done, ImVec2(-1.0f, 0.0f), text.c_str());
            break;
        }
        case LevelBake::State::Finishing:
            ImGui::TextUnformatted("Bringing them to the game...");
            break;
        case LevelBake::State::Done:
            // With the same level and quality as before there is nothing to compute.
            ImGui::TextUnformatted(
                bake.seconds() < 1.0 ? "Ready" : std::format("Ready in {:.0f} s", bake.seconds()).c_str());
            break;
        case LevelBake::State::Cancelled:
            ImGui::TextUnformatted("Cancelled: those that were there stay");
            break;
        case LevelBake::State::Failed:
            ImGui::TextUnformatted("Failed: those that were there stay");
            if (ImGui::BeginChild("Errors", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders))
            {
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextUnformatted(bake.errors().c_str());
                ImGui::PopTextWrapPos();
            }
            ImGui::EndChild();
            break;
    }
}

} // namespace

BakePanel::Action BakePanel::draw(const Status& status, BakeQuality& quality,
                                  render::RenderSettings& settings)
{
    Action action = Action::None;
    if (ImGui::Begin(kWindowName))
    {
        if (status.objects > 0)
        {
            ImGui::Text("%u objects in %u %s", status.objects, status.pages,
                        status.pages == 1 ? "page" : "pages");
        }
        else
        {
            ImGui::TextDisabled("This level has none yet");
        }
        drawView(settings);
        ImGui::Separator();
        const bool isRunning = status.bake->isRunning();
        ImGui::BeginDisabled(isRunning);
        drawQuality(quality);
        ImGui::EndDisabled();
        if (isRunning)
        {
            if (ImGui::Button("Cancel###bake"))
            {
                action = Action::Cancel;
            }
        }
        else
        {
            ImGui::BeginDisabled(status.obstacle != nullptr);
            if (ImGui::Button(status.isModified ? "Save and bake###bake" : "Bake###bake"))
            {
                action = Action::Bake;
            }
            ImGui::SetItemTooltip(
                "Compute the light that the lamps bounce around the level, in place of what "
                "is there now. The editor goes on meanwhile");
            ImGui::EndDisabled();
            if (status.obstacle != nullptr)
            {
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextDisabled("%s", status.obstacle);
                ImGui::PopTextWrapPos();
            }
        }
        drawProgress(*status.bake);
    }
    ImGui::End();
    return action;
}

} // namespace kay::editor
