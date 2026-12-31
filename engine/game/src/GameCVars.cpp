// SPDX-License-Identifier: MIT
#include "kay/game/GameCVars.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace kay::game
{
namespace
{

// "camera.Fast: LeftShift  Gamepad.LeftStickPress"
[[nodiscard]] std::string describe(const ActionMap& actions, const BindingsFile& file, ActionId action)
{
    std::string text = actions.name(action) + ":";
    for (const InputBinding& binding : actions.bindings(action))
    {
        std::format_to(std::back_inserter(text), "  {}", toString(binding));
    }
    if (actions.bindings(action).empty())
    {
        text += "  none";
    }
    return file.isChanged(action) ? text + "  (changed)" : text;
}

[[nodiscard]] CVarReply noAction(std::string_view name)
{
    return {false, std::format("there is no action '{}': input.list shows them", name)};
}

// Whether one press moves both.
[[nodiscard]] bool overlap(const InputBinding& a, const InputBinding& b)
{
    const std::span aSources(a.sources.data(), a.sourceCount);
    const std::span bSources(b.sources.data(), b.sourceCount);
    return a.modifier == b.modifier && std::ranges::find_first_of(aSources, bSources) != aSources.end();
}

[[nodiscard]] CVarReply listActions(const ActionMap& actions, const BindingsFile& file,
                                    std::span<const std::string> arguments)
{
    if (arguments.size() > 1)
    {
        return {false, "usage: input.list [CONTEXT]"};
    }
    std::optional<ActionContextId> context;
    if (!arguments.empty())
    {
        context = actions.findContext(arguments[0]);
        if (!context)
        {
            return {false, std::format("there is no context '{}'", arguments[0])};
        }
    }
    std::string text;
    for (u32 i = 0; i < actions.actionCount(); ++i)
    {
        const ActionId action{i};
        if (!context || actions.context(action) == *context)
        {
            text += (text.empty() ? "" : "\n") + describe(actions, file, action);
        }
    }
    return {true, std::move(text)};
}

[[nodiscard]] CVarReply bindAction(const ActionMap& actions, BindingsFile& file,
                                   std::span<const std::string> arguments)
{
    if (arguments.size() < 2)
    {
        return {false, "usage: input.bind CONTEXT.ACTION BINDING..., or none in place of the bindings"};
    }
    const std::optional<ActionId> action = actions.findAction(arguments[0]);
    if (!action)
    {
        return noAction(arguments[0]);
    }
    std::vector<InputBinding> bindings;
    if (arguments.size() != 2 || arguments[1] != "none")
    {
        for (const std::string& text : arguments.subspan(1))
        {
            std::string error;
            const std::optional<InputBinding> binding = parseInputBinding(text, actions.type(*action), error);
            if (!binding)
            {
                return {false, std::move(error)};
            }
            bindings.push_back(*binding);
        }
    }
    if (bindings.size() > ActionMap::kMaxBindings)
    {
        return {false, std::format("an action has at most {} bindings", ActionMap::kMaxBindings)};
    }
    file.setBindings(*action, std::move(bindings));

    // Allowed, and often a mistake.
    std::string text = describe(actions, file, *action);
    for (u32 i = 0; i < actions.actionCount(); ++i)
    {
        const ActionId other{i};
        if (other == *action || actions.context(other) != actions.context(*action))
        {
            continue;
        }
        for (const InputBinding& binding : actions.bindings(other))
        {
            if (std::ranges::any_of(actions.bindings(*action),
                                    [&](const InputBinding& mine) { return overlap(mine, binding); }))
            {
                std::format_to(std::back_inserter(text), "\n{} moves {} too", toString(binding),
                               actions.name(other));
            }
        }
    }
    return {true, std::move(text)};
}

[[nodiscard]] CVarReply resetActions(const ActionMap& actions, BindingsFile& file,
                                     std::span<const std::string> arguments)
{
    if (arguments.size() > 1)
    {
        return {false, "usage: input.reset [CONTEXT.ACTION]"};
    }
    if (arguments.empty())
    {
        file.resetAll();
        return {true, "every action has its default bindings"};
    }
    const std::optional<ActionId> action = actions.findAction(arguments[0]);
    if (!action)
    {
        return noAction(arguments[0]);
    }
    file.reset(*action);
    return {true, describe(actions, file, *action)};
}

} // namespace

void registerCVars(CVarRegistry& registry, TimeControl& time)
{
    registry.addBool(
        {"game.paused", "Stops the time of the game; the camera goes on flying", CVarFlags::Development},
        time.paused);
    registry.addReal(
        {"game.speed", "How fast the time of the game passes: 1 is the real time", CVarFlags::Development},
        time.speed, kMinTimeSpeed, kMaxTimeSpeed);
    registry.addCommand({"game.step", "Pauses the game and runs one step of it", CVarFlags::Development}, "",
                        [&time](std::span<const std::string> arguments)
                        {
                            if (!arguments.empty())
                            {
                                return CVarReply{false, "usage: game.step"};
                            }
                            time.paused = true;
                            ++time.singleSteps;
                            return CVarReply{true, {}};
                        });
}

void registerCVars(CVarRegistry& registry, InputSettings& settings)
{
    registry.addReal({"input.mouseSensitivity", "How much the mouse turns the view", CVarFlags::Saved},
                     settings.mouseSensitivity, kMinSensitivity, kMaxSensitivity);
    registry.addReal(
        {"input.stickSensitivity", "How fast the stick of a gamepad turns the view", CVarFlags::Saved},
        settings.stickSensitivity, kMinSensitivity, kMaxSensitivity);
    registry.addBool({"input.invertMouseY", "Pushing the mouse away looks down", CVarFlags::Saved},
                     settings.invertMouseY);
    registry.addBool({"input.invertStickY", "Pushing the stick away looks down", CVarFlags::Saved},
                     settings.invertStickY);
    registry.addReal({"input.stickDeadZone",
                      "The part of the way of a stick, from the center, that counts "
                      "as nothing: more for a worn one",
                      CVarFlags::Saved},
                     settings.stickDeadZone, 0.0f, kMaxStickDeadZone);
    registry.addReal({"input.stickCurve",
                      "Above 1 a stick turns the view slowly at first, to aim, and fast "
                      "at the end of its way",
                      CVarFlags::Saved},
                     settings.stickCurve, kMinStickCurve, kMaxStickCurve);
}

void registerCVars(CVarRegistry& registry, CharacterSettings& settings)
{
    registry.addReal({"player.fieldOfView", "Of who walks: vertical, in degrees", CVarFlags::Saved},
                     settings.fieldOfView, kMinFieldOfView, kMaxFieldOfView);
    registry.addReal(
        {"player.cameraDistance", "Of the third person camera from the eyes, in meters", CVarFlags::Saved},
        settings.thirdPerson.distance, kMinCameraDistance, kMaxCameraDistance);
    registry.addReal(
        {"player.cameraHeight", "Of the third person camera above the eyes, in meters", CVarFlags::Saved},
        settings.thirdPerson.height, 0.0f, kMaxCameraHeight);
    CharacterMovement& movement = settings.movement;
    registry.addReal({"player.walkSpeed", "In meters per second", CVarFlags::Development}, movement.walkSpeed,
                     kMinCharacterSpeed, kMaxCharacterSpeed);
    registry.addReal({"player.runSpeed", "In meters per second", CVarFlags::Development}, movement.runSpeed,
                     kMinCharacterSpeed, kMaxCharacterSpeed);
    registry.addReal({"player.crouchSpeed", "In meters per second", CVarFlags::Development},
                     movement.crouchSpeed, kMinCharacterSpeed, kMaxCharacterSpeed);
    registry.addReal({"player.jumpHeight", "In meters", CVarFlags::Development}, movement.jumpHeight, 0.0f,
                     kMaxJumpHeight);
}

void registerCommands(CVarRegistry& registry, ActionMap& actions, BindingsFile& file)
{
    registry.addCommand({"input.list", "Shows the actions and what moves them"}, "[CONTEXT]",
                        [&actions, &file](std::span<const std::string> arguments)
                        { return listActions(actions, file, arguments); });
    registry.addCommand(
        {"input.bind", "Changes what moves an action: input.bind camera.Fast LeftShift Gamepad.South"},
        "CONTEXT.ACTION BINDING...", [&actions, &file](std::span<const std::string> arguments)
        { return bindAction(actions, file, arguments); });
    registry.addCommand({"input.reset", "Gives an action, or all of them, the default bindings"},
                        "[CONTEXT.ACTION]", [&actions, &file](std::span<const std::string> arguments)
                        { return resetActions(actions, file, arguments); });
}

} // namespace kay::game
