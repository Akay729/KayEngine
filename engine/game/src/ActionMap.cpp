// SPDX-License-Identifier: MIT
#include "kay/game/ActionMap.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "kay/core/Assert.h"

namespace kay::game
{
namespace
{

using Kind = InputSource::Kind;

// After a stall (a window drag, a breakpoint) a stick that is held does not spin the view around.
constexpr f32 kLongestLookSeconds = 0.1f;

[[nodiscard]] constexpr char lowerCase(char character)
{
    return character >= 'A' && character <= 'Z' ? static_cast<char>(character + ('a' - 'A')) : character;
}

[[nodiscard]] bool sameName(std::string_view a, std::string_view b)
{
    return std::ranges::equal(a, b, {}, lowerCase, lowerCase);
}

[[nodiscard]] bool isValidName(std::string_view name)
{
    return !name.empty() && std::ranges::all_of(name,
                                                [](char character)
                                                {
                                                    const char lower = lowerCase(character);
                                                    return (lower >= 'a' && lower <= 'z') ||
                                                           (character >= '0' && character <= '9') ||
                                                           character == '_';
                                                });
}

[[nodiscard]] bool allFit(std::span<const InputBinding> bindings, ActionType type)
{
    return std::ranges::all_of(bindings, [type](const InputBinding& binding) { return fits(binding, type); });
}

[[nodiscard]] math::Vec2 withinCircle(const math::Vec2& value)
{
    const f32 length = glm::length(value);
    return length > 1.0f ? value / length : value;
}

// Where a stick is, x to the right and y up.
[[nodiscard]] math::Vec2 stickOf(Kind kind, const platform::Input& input)
{
    using platform::GamepadAxis;
    return kind == Kind::LeftStick
               ? math::Vec2(input.gamepadAxis(GamepadAxis::LeftX), -input.gamepadAxis(GamepadAxis::LeftY))
               : math::Vec2(input.gamepadAxis(GamepadAxis::RightX), -input.gamepadAxis(GamepadAxis::RightY));
}

} // namespace

ActionContextId ActionMap::addContext(const ActionContextDesc& desc)
{
    KAY_ASSERT_MSG(isValidName(desc.name), "'{}' cannot be the name of a context", desc.name);
    KAY_ASSERT_MSG(!findContext(desc.name), "there is already a context '{}'", desc.name);
    const ActionContextId id{contextCount()};
    // After those with the same priority.
    const auto place = std::ranges::find_if(m_order, [&](ActionContextId other)
                                            { return at(other).priority < desc.priority; });
    m_order.insert(place, id);
    m_contexts.push_back(Context{std::string(desc.name), desc.priority, desc.consumes, desc.enabled, {}});
    return id;
}

ActionId ActionMap::addAction(ActionContextId context, std::string_view name, ActionType type)
{
    KAY_ASSERT_MSG(isValidName(name), "'{}' cannot be the name of an action", name);
    const ActionId id{actionCount()};
    Action action;
    action.name = at(context).name + "." + std::string(name);
    action.context = context;
    action.type = type;
    KAY_ASSERT_MSG(!findAction(action.name), "there is already an action '{}'", action.name);
    m_actions.push_back(std::move(action));
    at(context).actions.push_back(id);
    return id;
}

void ActionMap::setEnabled(ActionContextId context, bool enabled)
{
    at(context).enabled = enabled;
}

bool ActionMap::isEnabled(ActionContextId context) const
{
    return at(context).enabled;
}

void ActionMap::setBindings(ActionId action, std::vector<InputBinding> bindings)
{
    Action& changed = at(action);
    KAY_ASSERT_MSG(bindings.size() <= kMaxBindings, "{} bindings for '{}'", bindings.size(), changed.name);
    KAY_ASSERT_MSG(allFit(bindings, changed.type), "a binding is not for '{}', a {}", changed.name,
                   toString(changed.type));
    changed.bindings = std::move(bindings);
    changed.held.reset();
}

std::span<const InputBinding> ActionMap::bindings(ActionId action) const
{
    return at(action).bindings;
}

void ActionMap::update(const platform::Input& input, const InputSettings& settings, f32 seconds,
                       InputAccess access)
{
    updateTriggers(input);
    updateWheel(access.mouse ? input.wheelDelta() : 0.0f);
    m_mouseFollowed = false;

    Frame frame;
    frame.input = &input;
    frame.settings = &settings;
    frame.seconds = std::clamp(seconds, 0.0f, kLongestLookSeconds);
    if (!access.keyboard)
    {
        for (u32 key = 0; key < platform::kKeyCount; ++key)
        {
            frame.taken.set(key);
        }
    }
    if (!access.mouse)
    {
        for (u32 button = 0; button < platform::kMouseButtonCount; ++button)
        {
            frame.taken.set(kFirstMouseButton + button);
        }
        for (const Kind kind : {Kind::WheelUp, Kind::WheelDown, Kind::MouseMotion})
        {
            frame.taken.set(indexOf(InputSource{kind, 0}));
        }
    }

    for (const ActionContextId id : m_order)
    {
        const Context& context = at(id);
        if (context.enabled)
        {
            findChords(context, frame);
        }
        for (const ActionId actionId : context.actions)
        {
            Action& action = at(actionId);
            if (!context.enabled)
            {
                // The steps still to come see that it is released, not that it was pressed.
                const bool wasDown = action.frame.down;
                action.held.reset();
                action.frame = ActionState{};
                action.frame.released = wasDown;
                action.pendingPressed = false;
                action.pendingReleased |= wasDown;
                action.pendingLook = math::Vec2(0.0f);
            }
            else if (action.type == ActionType::Button)
            {
                updateButton(action, frame);
            }
            else
            {
                updateAxis(action, frame);
            }
        }
        if (context.enabled)
        {
            consume(context, frame);
        }
    }
}

const ActionState& ActionMap::state(ActionId action) const
{
    return at(action).frame;
}

void ActionMap::beginStep()
{
    for (Action& action : m_actions)
    {
        const bool wasDown = action.step.down;
        action.step.down = action.frame.down;
        action.step.pressed = std::exchange(action.pendingPressed, false);
        action.step.released =
            std::exchange(action.pendingReleased, false) && (wasDown || action.step.pressed);
        const math::Vec2 turned = std::exchange(action.pendingLook, math::Vec2(0.0f));
        action.step.value = action.type == ActionType::Look ? turned : action.frame.value;
    }
}

const ActionState& ActionMap::stepState(ActionId action) const
{
    return at(action).step;
}

ActionType ActionMap::type(ActionId action) const
{
    return at(action).type;
}

const std::string& ActionMap::name(ActionId action) const
{
    return at(action).name;
}

ActionContextId ActionMap::context(ActionId action) const
{
    return at(action).context;
}

const std::string& ActionMap::name(ActionContextId context) const
{
    return at(context).name;
}

std::optional<ActionContextId> ActionMap::findContext(std::string_view name) const
{
    for (u32 i = 0; i < contextCount(); ++i)
    {
        if (sameName(m_contexts[i].name, name))
        {
            return ActionContextId{i};
        }
    }
    return std::nullopt;
}

std::optional<ActionId> ActionMap::findAction(std::string_view name) const
{
    for (u32 i = 0; i < actionCount(); ++i)
    {
        if (sameName(m_actions[i].name, name))
        {
            return ActionId{i};
        }
    }
    return std::nullopt;
}

u32 ActionMap::indexOf(const InputSource& source)
{
    switch (source.kind)
    {
        case Kind::Key:
            return source.code;
        case Kind::MouseButton:
            return kFirstMouseButton + source.code;
        case Kind::GamepadButton:
            return kFirstGamepadButton + source.code;
        case Kind::WheelUp:
            return kFirstOther;
        case Kind::WheelDown:
            return kFirstOther + 1;
        case Kind::MouseMotion:
            return kFirstOther + 2;
        case Kind::LeftTrigger:
            return kFirstOther + 3;
        case Kind::RightTrigger:
            return kFirstOther + 4;
        case Kind::LeftStick:
            return kFirstOther + 5;
        case Kind::RightStick:
            return kFirstOther + 6;
    }
    return 0;
}

void ActionMap::updateTriggers(const platform::Input& input)
{
    constexpr std::array kAxes = {platform::GamepadAxis::LeftTrigger, platform::GamepadAxis::RightTrigger};
    for (usize i = 0; i < m_triggers.size(); ++i)
    {
        Trigger& trigger = m_triggers[i];
        const bool wasDown = trigger.down;
        trigger.down = input.gamepadAxis(kAxes[i]) >= (wasDown ? kTriggerReleased : kTriggerPressed);
        trigger.pressed = trigger.down && !wasDown;
        trigger.released = !trigger.down && wasDown;
    }
}

void ActionMap::updateWheel(f32 delta)
{
    // The other way at once: the rest of the notches was for before.
    if (delta * m_wheel < 0.0f)
    {
        m_wheel = 0.0f;
    }
    // Some mice send parts of a notch.
    m_wheel = std::clamp(m_wheel + delta, -kMaxWheelNotches, kMaxWheelNotches);
    m_wheelNotch = m_wheel >= 1.0f ? 1 : m_wheel <= -1.0f ? -1 : 0;
    m_wheel -= static_cast<f32>(m_wheelNotch);
}

void ActionMap::findChords(const Context& context, Frame& frame) const
{
    frame.chorded.reset();
    for (const ActionId id : context.actions)
    {
        for (const InputBinding& binding : at(id).bindings)
        {
            if (binding.modifier && isActive(binding, frame))
            {
                for (usize i = 0; i < binding.sourceCount; ++i)
                {
                    frame.chorded.set(indexOf(binding.sources[i]));
                }
            }
        }
    }
}

void ActionMap::consume(const Context& context, Frame& frame) const
{
    if (context.consumes == InputConsumption::All)
    {
        frame.taken.set();
        return;
    }
    if (context.consumes == InputConsumption::None)
    {
        return;
    }
    // Those of the chords that are held first: a modifier that is taken here is still held for them.
    frame.taken |= frame.chorded;
    for (const ActionId id : context.actions)
    {
        for (const InputBinding& binding : at(id).bindings)
        {
            for (usize i = 0; i < binding.sourceCount && !binding.modifier; ++i)
            {
                frame.taken.set(indexOf(binding.sources[i]));
            }
        }
    }
}

void ActionMap::updateButton(Action& action, const Frame& frame)
{
    bool pressed = false;    // a binding has gone down
    bool heldAlways = false; // one was down before, and has never been released
    std::bitset<kMaxBindings> held;
    for (usize i = 0; i < action.bindings.size(); ++i)
    {
        const InputBinding& binding = action.bindings[i];
        if (!isActive(binding, frame) || !isFree(binding, 0, frame))
        {
            continue;
        }
        const InputSource& source = binding.sources[0];
        const bool down = isDown(source, *frame.input);
        const bool goesDown = wasPressed(source, *frame.input);
        pressed |= goesDown;
        held[i] = down && (goesDown || action.held[i]);
        heldAlways |= down && action.held[i] && !wasReleased(source, *frame.input);
    }
    action.held = held;

    ActionState& state = action.frame;
    const bool wasDown = state.down;
    state.down = held.any();
    state.pressed = pressed && !heldAlways;
    state.released = (wasDown && !heldAlways) || (state.pressed && !state.down);
    action.pendingPressed |= state.pressed;
    action.pendingReleased |= state.released;
}

void ActionMap::updateAxis(Action& action, const Frame& frame)
{
    const InputSettings& settings = *frame.settings;
    math::Vec2 deflection(0.0f); // of keys, buttons and sticks
    math::Vec2 look(0.0f);       // in radians
    for (const InputBinding& binding : action.bindings)
    {
        if (!isActive(binding, frame))
        {
            continue;
        }
        if (binding.sourceCount == 2)
        {
            deflection.x += amount(binding, 1, frame) - amount(binding, 0, frame);
            continue;
        }
        if (binding.sourceCount == 4)
        {
            const math::Vec2 keys(amount(binding, 1, frame) - amount(binding, 0, frame),
                                  amount(binding, 3, frame) - amount(binding, 2, frame));
            deflection += keys;
            look += withinCircle(keys) * (kLookRadiansPerSecond * frame.seconds);
            continue;
        }
        if (!isFree(binding, 0, frame))
        {
            continue;
        }
        if (binding.sources[0].kind == Kind::MouseMotion)
        {
            m_mouseFollowed = true;
            // Down is positive for the pointer.
            const math::Vec2 pixels(frame.input->mouseDeltaX(), -frame.input->mouseDeltaY());
            look += pixels * math::Vec2(1.0f, settings.invertMouseY ? -1.0f : 1.0f) *
                    (kLookRadiansPerPixel * settings.mouseSensitivity);
            continue;
        }
        const math::Vec2 stick =
            withoutDeadZone(stickOf(binding.sources[0].kind, *frame.input), settings.stickDeadZone);
        deflection += stick;
        look += withCurve(stick, settings.stickCurve) *
                math::Vec2(1.0f, settings.invertStickY ? -1.0f : 1.0f) *
                (kLookRadiansPerSecond * settings.stickSensitivity * frame.seconds);
    }

    if (action.type == ActionType::Look)
    {
        action.frame.value = look;
        action.pendingLook += look;
    }
    else
    {
        action.frame.value = withinCircle(deflection);
    }
}

bool ActionMap::isActive(const InputBinding& binding, const Frame& frame) const
{
    return !binding.modifier ||
           (!frame.taken[indexOf(*binding.modifier)] && isDown(*binding.modifier, *frame.input));
}

bool ActionMap::isFree(const InputBinding& binding, usize index, const Frame& frame)
{
    const u32 source = indexOf(binding.sources[index]);
    return !frame.taken[source] && (binding.modifier || !frame.chorded[source]);
}

f32 ActionMap::amount(const InputBinding& binding, usize index, const Frame& frame) const
{
    if (!isFree(binding, index, frame))
    {
        return 0.0f;
    }
    const InputSource& source = binding.sources[index];
    if (source.kind == Kind::LeftTrigger || source.kind == Kind::RightTrigger)
    {
        const f32 pulled =
            frame.input->gamepadAxis(source.kind == Kind::LeftTrigger ? platform::GamepadAxis::LeftTrigger
                                                                      : platform::GamepadAxis::RightTrigger);
        return std::clamp((pulled - kTriggerDeadZone) / (1.0f - kTriggerDeadZone), 0.0f, 1.0f);
    }
    return isDown(source, *frame.input) ? 1.0f : 0.0f;
}

bool ActionMap::isDown(const InputSource& source, const platform::Input& input) const
{
    switch (source.kind)
    {
        case Kind::Key:
            return input.isKeyDown(static_cast<platform::Key>(source.code));
        case Kind::MouseButton:
            return input.isMouseButtonDown(static_cast<platform::MouseButton>(source.code));
        case Kind::GamepadButton:
            return input.isGamepadButtonDown(static_cast<platform::GamepadButton>(source.code));
        case Kind::LeftTrigger:
            return m_triggers[0].down;
        case Kind::RightTrigger:
            return m_triggers[1].down;
        case Kind::WheelUp: // a notch is over as soon as it is felt
        case Kind::WheelDown:
        case Kind::MouseMotion:
        case Kind::LeftStick:
        case Kind::RightStick:
            break;
    }
    return false;
}

bool ActionMap::wasPressed(const InputSource& source, const platform::Input& input) const
{
    switch (source.kind)
    {
        case Kind::Key:
            return input.wasKeyPressed(static_cast<platform::Key>(source.code));
        case Kind::MouseButton:
            return input.wasMouseButtonPressed(static_cast<platform::MouseButton>(source.code));
        case Kind::GamepadButton:
            return input.wasGamepadButtonPressed(static_cast<platform::GamepadButton>(source.code));
        case Kind::LeftTrigger:
            return m_triggers[0].pressed;
        case Kind::RightTrigger:
            return m_triggers[1].pressed;
        case Kind::WheelUp:
            return m_wheelNotch > 0;
        case Kind::WheelDown:
            return m_wheelNotch < 0;
        case Kind::MouseMotion:
        case Kind::LeftStick:
        case Kind::RightStick:
            break;
    }
    return false;
}

bool ActionMap::wasReleased(const InputSource& source, const platform::Input& input) const
{
    switch (source.kind)
    {
        case Kind::Key:
            return input.wasKeyReleased(static_cast<platform::Key>(source.code));
        case Kind::MouseButton:
            return input.wasMouseButtonReleased(static_cast<platform::MouseButton>(source.code));
        case Kind::GamepadButton:
            return input.wasGamepadButtonReleased(static_cast<platform::GamepadButton>(source.code));
        case Kind::LeftTrigger:
            return m_triggers[0].released;
        case Kind::RightTrigger:
            return m_triggers[1].released;
        case Kind::WheelUp:
        case Kind::WheelDown:
        case Kind::MouseMotion:
        case Kind::LeftStick:
        case Kind::RightStick:
            break;
    }
    return false;
}

ActionMap::Context& ActionMap::at(ActionContextId context)
{
    KAY_ASSERT_MSG(static_cast<usize>(context) < m_contexts.size(), "not a context of this map");
    return m_contexts[static_cast<usize>(context)];
}

const ActionMap::Context& ActionMap::at(ActionContextId context) const
{
    KAY_ASSERT_MSG(static_cast<usize>(context) < m_contexts.size(), "not a context of this map");
    return m_contexts[static_cast<usize>(context)];
}

ActionMap::Action& ActionMap::at(ActionId action)
{
    KAY_ASSERT_MSG(static_cast<usize>(action) < m_actions.size(), "not an action of this map");
    return m_actions[static_cast<usize>(action)];
}

const ActionMap::Action& ActionMap::at(ActionId action) const
{
    KAY_ASSERT_MSG(static_cast<usize>(action) < m_actions.size(), "not an action of this map");
    return m_actions[static_cast<usize>(action)];
}

} // namespace kay::game
