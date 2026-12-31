// SPDX-License-Identifier: MIT
#include "kay/game/InputBinding.h"

#include <algorithm>
#include <format>
#include <iterator>

namespace kay::game
{
namespace
{

using Kind = InputSource::Kind;

constexpr std::string_view kMousePrefix = "Mouse.";
constexpr std::string_view kGamepadPrefix = "Gamepad.";

struct NamedSource
{
    Kind kind;
    std::string_view name;
};

// Besides the buttons, which platform names.
constexpr std::array kMouseSources = {
    NamedSource{Kind::WheelUp, "WheelUp"},
    NamedSource{Kind::WheelDown, "WheelDown"},
    NamedSource{Kind::MouseMotion, "Motion"},
};
constexpr std::array kGamepadSources = {
    NamedSource{Kind::LeftTrigger, "LeftTrigger"},
    NamedSource{Kind::RightTrigger, "RightTrigger"},
    NamedSource{Kind::LeftStick, "LeftStick"},
    NamedSource{Kind::RightStick, "RightStick"},
};

[[nodiscard]] constexpr char lowerCase(char character)
{
    return character >= 'A' && character <= 'Z' ? static_cast<char>(character + ('a' - 'A')) : character;
}

[[nodiscard]] bool sameName(std::string_view a, std::string_view b)
{
    return std::ranges::equal(a, b, {}, lowerCase, lowerCase);
}

template <usize Count>
[[nodiscard]] std::optional<InputSource> findSource(const std::array<NamedSource, Count>& table,
                                                    std::string_view name)
{
    const auto found = std::ranges::find_if(table, [name](const NamedSource& source)
                                            { return sameName(source.name, name); });
    return found != table.end() ? std::optional(InputSource{found->kind, 0}) : std::nullopt;
}

[[nodiscard]] std::optional<InputSource> parseSource(std::string_view text)
{
    const auto afterPrefix = [text](std::string_view prefix) -> std::optional<std::string_view>
    {
        return sameName(text.substr(0, prefix.size()), prefix) ? std::optional(text.substr(prefix.size()))
                                                               : std::nullopt;
    };
    if (const std::optional<std::string_view> name = afterPrefix(kMousePrefix))
    {
        if (const std::optional<platform::MouseButton> button = platform::mouseButtonFromName(*name))
        {
            return InputSource{Kind::MouseButton, static_cast<u16>(*button)};
        }
        return findSource(kMouseSources, *name);
    }
    if (const std::optional<std::string_view> name = afterPrefix(kGamepadPrefix))
    {
        if (const std::optional<platform::GamepadButton> button = platform::gamepadButtonFromName(*name))
        {
            return InputSource{Kind::GamepadButton, static_cast<u16>(*button)};
        }
        return findSource(kGamepadSources, *name);
    }
    const std::optional<platform::Key> key = platform::keyFromName(text);
    return key ? std::optional(InputSource{Kind::Key, static_cast<u16>(*key)}) : std::nullopt;
}

// Whether it can be held: a key, a button or a trigger.
[[nodiscard]] bool canBeHeld(const InputSource& source)
{
    return source.kind == Kind::Key || source.kind == Kind::MouseButton ||
           source.kind == Kind::GamepadButton || source.kind == Kind::LeftTrigger ||
           source.kind == Kind::RightTrigger;
}

[[nodiscard]] bool isStick(const InputSource& source)
{
    return source.kind == Kind::LeftStick || source.kind == Kind::RightStick;
}

// What an action of `type` wants, for the messages.
[[nodiscard]] std::string_view expected(ActionType type)
{
    switch (type)
    {
        case ActionType::Button:
            return "a key or a button, such as Space or Gamepad.South";
        case ActionType::Axis1D:
            return "two keys or buttons, the negative one and the positive one, such as Q,E";
        case ActionType::Axis2D:
            return "a stick, or four keys, left, right, down and up, such as A,D,S,W";
        case ActionType::Look:
            return "Mouse.Motion, a stick, or four keys, left, right, down and up";
    }
    return {};
}

} // namespace

std::string_view toString(ActionType type)
{
    switch (type)
    {
        case ActionType::Button:
            return "button";
        case ActionType::Axis1D:
            return "axis";
        case ActionType::Axis2D:
            return "2D axis";
        case ActionType::Look:
            return "look";
    }
    return "unknown";
}

bool fits(const InputBinding& binding, ActionType type)
{
    const InputSource& first = binding.sources[0];
    const bool allHeld = std::all_of(binding.sources.begin(), binding.sources.begin() + binding.sourceCount,
                                     [](const InputSource& source) { return canBeHeld(source); });
    switch (type)
    {
        case ActionType::Button:
            return binding.sourceCount == 1 &&
                   (allHeld || first.kind == Kind::WheelUp || first.kind == Kind::WheelDown);
        case ActionType::Axis1D:
            return binding.sourceCount == 2 && allHeld;
        case ActionType::Axis2D:
            return binding.sourceCount == 4 ? allHeld : binding.sourceCount == 1 && isStick(first);
        case ActionType::Look:
            return binding.sourceCount == 4
                       ? allHeld
                       : binding.sourceCount == 1 && (isStick(first) || first.kind == Kind::MouseMotion);
    }
    return false;
}

std::string toString(const InputSource& source)
{
    const auto named = [&source](const auto& table) -> std::string_view
    {
        const auto found = std::ranges::find(table, source.kind, &NamedSource::kind);
        return found != table.end() ? found->name : std::string_view("Unknown");
    };
    switch (source.kind)
    {
        case Kind::Key:
            return std::string(platform::toString(static_cast<platform::Key>(source.code)));
        case Kind::MouseButton:
            return std::format("{}{}", kMousePrefix,
                               platform::toString(static_cast<platform::MouseButton>(source.code)));
        case Kind::WheelUp:
        case Kind::WheelDown:
        case Kind::MouseMotion:
            return std::format("{}{}", kMousePrefix, named(kMouseSources));
        case Kind::GamepadButton:
            return std::format("{}{}", kGamepadPrefix,
                               platform::toString(static_cast<platform::GamepadButton>(source.code)));
        case Kind::LeftTrigger:
        case Kind::RightTrigger:
        case Kind::LeftStick:
        case Kind::RightStick:
            return std::format("{}{}", kGamepadPrefix, named(kGamepadSources));
    }
    return "Unknown";
}

std::string toString(const InputBinding& binding)
{
    std::string text;
    if (binding.modifier)
    {
        text = toString(*binding.modifier) + "+";
    }
    for (u8 i = 0; i < binding.sourceCount; ++i)
    {
        std::format_to(std::back_inserter(text), "{}{}", i > 0 ? "," : "", toString(binding.sources[i]));
    }
    return text;
}

std::optional<InputBinding> parseInputBinding(std::string_view text, ActionType type, std::string& error)
{
    InputBinding binding;
    std::string_view rest = text;
    const auto parseNext = [&error](std::string_view name) -> std::optional<InputSource>
    {
        const std::optional<InputSource> source = parseSource(name);
        if (!source)
        {
            error = name.empty() ? std::string("a key or a button is missing")
                                 : std::format("'{}' is not a key, a button or an axis", name);
        }
        return source;
    };
    if (const usize plus = rest.find('+'); plus != std::string_view::npos)
    {
        binding.modifier = parseNext(rest.substr(0, plus));
        if (!binding.modifier)
        {
            return std::nullopt;
        }
        if (!canBeHeld(*binding.modifier))
        {
            error = std::format("'{}' cannot be held", toString(*binding.modifier));
            return std::nullopt;
        }
        rest.remove_prefix(plus + 1);
    }
    for (;;)
    {
        const usize comma = rest.find(',');
        const std::optional<InputSource> source = parseNext(rest.substr(0, comma));
        if (!source)
        {
            return std::nullopt;
        }
        if (binding.sourceCount == binding.sources.size())
        {
            error = std::format("'{}' has more than four keys", text);
            return std::nullopt;
        }
        binding.sources[binding.sourceCount++] = *source;
        if (comma == std::string_view::npos)
        {
            break;
        }
        rest.remove_prefix(comma + 1);
    }
    if (!fits(binding, type))
    {
        error = std::format("'{}' is not for this action, which wants {}", text, expected(type));
        return std::nullopt;
    }
    return binding;
}

} // namespace kay::game
