// SPDX-License-Identifier: MIT
#include "PlayerInput.h"

#include <string>
#include <string_view>

#include <imgui.h>

#include "kay/game/GameCVars.h"
#include "kay/math/Math.h"
#include "kay/platform/Gamepad.h"

namespace kay::sandbox
{
namespace
{

// The button "Rumble".
constexpr f32 kRumbleStrength = 0.6f;
constexpr f32 kRumbleSeconds = 0.4f;

[[nodiscard]] game::ActionContextDesc contextNamed(std::string_view name)
{
    game::ActionContextDesc desc;
    desc.name = name;
    return desc;
}
// It takes nothing from the camera and from who walks, who move in the same scene with other keys.
[[nodiscard]] game::ActionContextDesc playgroundContext()
{
    game::ActionContextDesc desc = contextNamed("playground");
    desc.enabled = false;
    return desc;
}

// What an action is doing.
void drawValue(const game::ActionState& state, game::ActionType type)
{
    switch (type)
    {
        case game::ActionType::Button:
            ImGui::TextUnformatted(state.down ? "down" : "-");
            break;
        case game::ActionType::Axis1D:
            ImGui::Text("%.2f", static_cast<f64>(state.value.x));
            break;
        case game::ActionType::Axis2D:
            ImGui::Text("%.2f, %.2f", static_cast<f64>(state.value.x), static_cast<f64>(state.value.y));
            break;
        case game::ActionType::Look:
            ImGui::Text("%.2f\xC2\xB0, %.2f\xC2\xB0", static_cast<f64>(math::degrees(state.value.x)),
                        static_cast<f64>(math::degrees(state.value.y)));
            break;
    }
}

} // namespace

PlayerInput::PlayerInput(const io::FileSystem& files, bool remembersBindings)
    : m_camera(game::addFlyCameraActions(m_actions)), m_player(game::addCharacterActions(m_actions)),
      m_sandbox(m_actions.addContext(contextNamed("sandbox"))),
      m_walk(m_actions.addAction(m_sandbox, "Walk", game::ActionType::Button)),
      m_freeMouse(m_actions.addAction(m_sandbox, "FreeMouse", game::ActionType::Button)),
      m_playground(m_actions.addContext(playgroundContext())),
      m_throw(m_actions.addAction(m_playground, "Throw", game::ActionType::Button)),
      m_reset(m_actions.addAction(m_playground, "Reset", game::ActionType::Button)),
      m_bindings(files, m_actions,
                 {"content:/input/default.json", remembersBindings ? "user:/input.json" : ""})
{
    m_actions.setEnabled(m_player.context, false);
}

void PlayerInput::registerCVars(CVarRegistry& registry)
{
    game::registerCVars(registry, m_settings);
    game::registerCommands(registry, m_actions, m_bindings);
}

bool PlayerInput::load()
{
    return m_bindings.load();
}

void PlayerInput::update(const platform::Input& input, u64 frameNanoseconds, game::InputAccess access)
{
    m_actions.update(input, m_settings, static_cast<f32>(static_cast<f64>(frameNanoseconds) * 1e-9), access);
}

game::FlyCameraInput PlayerInput::camera() const
{
    return game::flyCameraInput(m_actions, m_camera);
}

void PlayerInput::enablePlayer(bool enabled)
{
    m_actions.setEnabled(m_camera.context, !enabled);
    m_actions.setEnabled(m_player.context, enabled);
}

game::CharacterInput PlayerInput::character(f32 yaw) const
{
    return game::characterInput(m_actions, m_player, yaw);
}

void PlayerInput::drawPanelSection(const platform::Input& input, platform::Platform& platform)
{
    if (!ImGui::CollapsingHeader("Input"))
    {
        return;
    }
    const platform::GamepadInfo* const gamepad = input.activeGamepad();
    if (gamepad != nullptr)
    {
        ImGui::Text("Gamepad: %s", gamepad->name.c_str());
        ImGui::SetItemTooltip("%u connected. This is the one used last.", input.gamepadCount());
        ImGui::BeginDisabled(!gamepad->canRumble);
        if (ImGui::Button("Rumble"))
        {
            platform.rumble(gamepad->id, kRumbleStrength, kRumbleStrength, kRumbleSeconds);
        }
        ImGui::EndDisabled();
    }
    else
    {
        ImGui::TextUnformatted("No gamepad");
    }

    constexpr ImGuiSliderFlags kFlags = ImGuiSliderFlags_AlwaysClamp;
    ImGui::SliderFloat("Mouse sensitivity", &m_settings.mouseSensitivity, game::kMinSensitivity,
                       game::kMaxSensitivity, "%.2f", kFlags | ImGuiSliderFlags_Logarithmic);
    ImGui::SliderFloat("Stick sensitivity", &m_settings.stickSensitivity, game::kMinSensitivity,
                       game::kMaxSensitivity, "%.2f", kFlags | ImGuiSliderFlags_Logarithmic);
    ImGui::Checkbox("Invert the mouse", &m_settings.invertMouseY);
    ImGui::SetItemTooltip("Pushing it away looks down.");
    ImGui::SameLine();
    ImGui::Checkbox("Invert the stick", &m_settings.invertStickY);
    ImGui::SliderFloat("Stick dead zone", &m_settings.stickDeadZone, 0.0f, game::kMaxStickDeadZone, "%.2f",
                       kFlags);
    ImGui::SetItemTooltip("The part of its way that counts as nothing. Raise it when the camera moves with "
                          "nobody on the stick.");
    ImGui::SliderFloat("Stick curve", &m_settings.stickCurve, game::kMinStickCurve, game::kMaxStickCurve,
                       "%.1f", kFlags);
    ImGui::SetItemTooltip(
        "Above 1 the stick turns the view slowly at first, and fast at the end of its way.");

    bool anyChanged = false;
    if (ImGui::BeginTable("Actions", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableSetupColumn("Action");
        ImGui::TableSetupColumn("Moved by");
        ImGui::TableSetupColumn("Now");
        ImGui::TableHeadersRow();
        for (u32 i = 0; i < m_actions.actionCount(); ++i)
        {
            const game::ActionId action{i};
            anyChanged |= m_bindings.isChanged(action);
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(m_actions.name(action).c_str());
            ImGui::TableNextColumn();
            for (const game::InputBinding& binding : m_actions.bindings(action))
            {
                ImGui::TextUnformatted(toString(binding).c_str());
            }
            ImGui::TableNextColumn();
            drawValue(m_actions.state(action), m_actions.type(action));
        }
        ImGui::EndTable();
    }
    ImGui::BeginDisabled(!anyChanged);
    if (ImGui::Button("Default bindings"))
    {
        m_bindings.resetAll();
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("The command input.bind of the console (F2) changes them.");
}

} // namespace kay::sandbox
