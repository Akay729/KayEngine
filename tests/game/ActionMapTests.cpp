// SPDX-License-Identifier: MIT
// The actions of the game from the keys, the mouse and the gamepad, as a player uses them.
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "AllocationCounter.h"
#include "kay/game/ActionMap.h"

using doctest::Approx;
using kay::f32;
using kay::u32;
using kay::game::ActionContextDesc;
using kay::game::ActionContextId;
using kay::game::ActionId;
using kay::game::ActionMap;
using kay::game::ActionState;
using kay::game::ActionType;
using kay::game::InputAccess;
using kay::game::InputBinding;
using kay::game::InputConsumption;
using kay::game::InputSettings;
using kay::math::Vec2;
using kay::platform::GamepadAxis;
using kay::platform::GamepadButton;
using kay::platform::Key;
using kay::platform::MouseButton;

namespace
{

constexpr f32 kFrameSeconds = 1.0f / 60.0f;
constexpr kay::platform::GamepadId kGamepad = 7;

// A map and the hands of its player.
class Player
{
public:
    Player()
    {
        kay::platform::GamepadInfo info;
        info.id = kGamepad;
        input.onGamepadConnected(info);
    }

    ActionContextId context(std::string_view name, kay::i32 priority = 0,
                            InputConsumption consumes = InputConsumption::Bound)
    {
        ActionContextDesc desc;
        desc.name = name;
        desc.priority = priority;
        desc.consumes = consumes;
        return actions.addContext(desc);
    }

    ActionId action(ActionContextId context, std::string_view name, ActionType type,
                    std::initializer_list<std::string_view> bindings)
    {
        const ActionId id = actions.addAction(context, name, type);
        bind(id, bindings);
        return id;
    }

    void bind(ActionId id, std::initializer_list<std::string_view> texts)
    {
        std::vector<InputBinding> bindings;
        for (const std::string_view text : texts)
        {
            std::string error;
            const auto binding = kay::game::parseInputBinding(text, actions.type(id), error);
            CAPTURE(error);
            REQUIRE(binding.has_value());
            bindings.push_back(*binding);
        }
        actions.setBindings(id, std::move(bindings));
    }

    // What has happened since the last frame, then the next begins.
    void frame(InputAccess access = {})
    {
        actions.update(input, settings, kFrameSeconds, access);
        input.beginFrame();
    }

    void key(Key which, bool down) { input.onKey(which, down); }
    void axis(GamepadAxis which, f32 value) { input.onGamepadAxis(kGamepad, which, value); }

    kay::platform::Input input;
    InputSettings settings;
    ActionMap actions;
};

// "down pressed released", those that are true.
[[nodiscard]] std::string edges(const ActionState& state)
{
    std::string text;
    for (const auto& [isSet, name] : {std::pair{state.down, "down"}, std::pair{state.pressed, "pressed"},
                                      std::pair{state.released, "released"}})
    {
        if (isSet)
        {
            text += (text.empty() ? "" : " ") + std::string(name);
        }
    }
    return text;
}

} // namespace

TEST_CASE("game::ActionMap: a button is pressed, held and released, by any of its bindings")
{
    Player player;
    const ActionContextId game = player.context("game");
    const ActionId jump = player.action(game, "Jump", ActionType::Button, {"Space", "Gamepad.South"});
    const auto now = [&]
    {
        return edges(player.actions.state(jump));
    };

    player.frame();
    CHECK(now() == "");
    player.key(Key::Space, true);
    player.frame();
    CHECK(now() == "down pressed");
    player.frame();
    CHECK(now() == "down");

    // The other button while the first is held is not another jump, and holds on after it.
    player.input.onGamepadButton(kGamepad, GamepadButton::South, true);
    player.frame();
    CHECK(now() == "down");
    player.key(Key::Space, false);
    player.frame();
    CHECK(now() == "down");
    player.input.onGamepadButton(kGamepad, GamepadButton::South, false);
    player.frame();
    CHECK(now() == "released");
    player.frame();
    CHECK(now() == "");

    // Faster than a frame.
    player.key(Key::Space, true);
    player.key(Key::Space, false);
    player.frame();
    CHECK(now() == "pressed released");
    player.frame();
    CHECK(now() == "");
    player.key(Key::Space, true);
    player.frame();
    player.key(Key::Space, false);
    player.key(Key::Space, true);
    player.frame();
    CHECK(now() == "down pressed released");

    // Other bindings, with the old one still held.
    player.bind(jump, {"J"});
    player.frame();
    CHECK(now() == "released");
}

TEST_CASE("game::ActionMap: a trigger is a button halfway, and does not tremble there")
{
    Player player;
    const ActionId fire =
        player.action(player.context("game"), "Fire", ActionType::Button, {"Gamepad.RightTrigger"});
    const auto pulled = [&](f32 value)
    {
        player.axis(GamepadAxis::RightTrigger, value);
        player.frame();
        return edges(player.actions.state(fire));
    };
    CHECK(pulled(0.3f) == "");
    CHECK(pulled(0.52f) == "down pressed");
    CHECK(pulled(0.48f) == "down");
    CHECK(pulled(0.52f) == "down");
    CHECK(pulled(0.3f) == "released");
    CHECK(pulled(0.48f) == "");
}

TEST_CASE("game::ActionMap: a notch of the wheel is a press, and parts of one add up")
{
    Player player;
    const ActionContextId game = player.context("game");
    const ActionId next = player.action(game, "Next", ActionType::Button, {"Mouse.WheelDown"});
    const ActionId previous = player.action(game, "Previous", ActionType::Button, {"Mouse.WheelUp"});
    const auto turned = [&](f32 notches)
    {
        player.input.onMouseWheel(notches);
        player.frame();
        return edges(player.actions.state(next)) + "/" + edges(player.actions.state(previous));
    };
    CHECK(turned(-1.0f) == "pressed released/");
    CHECK(turned(0.0f) == "/");
    CHECK(turned(0.5f) == "/");
    CHECK(turned(0.5f) == "/pressed released");
    CHECK(turned(0.0f) == "/");

    // Two in a frame are two presses; a wheel that spins freely stops soon after the hand.
    CHECK(turned(2.0f) == "/pressed released");
    CHECK(turned(0.0f) == "/pressed released");
    CHECK(turned(0.0f) == "/");
    u32 presses = turned(100.0f) == "/" ? 0u : 1u;
    for (int frame = 0; frame < 20; ++frame)
    {
        presses += turned(0.0f) == "/" ? 0u : 1u;
    }
    CHECK(presses == 4);
    // The other way at once.
    static_cast<void>(turned(3.0f));
    CHECK(turned(-1.0f) == "pressed released/");
    CHECK(turned(0.0f) == "/");
}

TEST_CASE("game::ActionMap: the axes from keys, triggers and sticks")
{
    Player player;
    const ActionContextId game = player.context("game");
    const ActionId move = player.action(game, "Move", ActionType::Axis2D, {"A,D,S,W", "Gamepad.LeftStick"});
    const ActionId rise =
        player.action(game, "Rise", ActionType::Axis1D, {"Q,E", "Gamepad.LeftTrigger,Gamepad.RightTrigger"});
    const auto moved = [&]
    {
        return player.actions.state(move).value;
    };
    const auto risen = [&]
    {
        return player.actions.state(rise).value.x;
    };

    player.key(Key::W, true);
    player.frame();
    CHECK((moved() == Vec2(0.0f, 1.0f)));
    player.key(Key::D, true); // not faster along the diagonal
    player.frame();
    CHECK(glm::length(moved()) == Approx(1.0f));
    CHECK(moved().x == Approx(moved().y));
    player.key(Key::A, true); // against D
    player.frame();
    CHECK((moved() == Vec2(0.0f, 1.0f)));
    for (const Key key : {Key::W, Key::A, Key::D})
    {
        player.key(key, false);
    }

    // Up is negative for SDL, and the way counts.
    player.axis(GamepadAxis::LeftY, -0.55f);
    player.frame();
    CHECK(moved().x == 0.0f);
    CHECK(moved().y == Approx(0.5f));
    player.axis(GamepadAxis::LeftY, -0.1f); // in the dead zone
    player.frame();
    CHECK((moved() == Vec2(0.0f)));
    player.axis(GamepadAxis::LeftY, 0.0f);
    player.axis(GamepadAxis::LeftX, -1.0f);
    player.key(Key::A, true); // both at once are not twice as fast
    player.frame();
    CHECK(moved().x == Approx(-1.0f));

    player.key(Key::E, true);
    player.frame();
    CHECK(risen() == 1.0f);
    player.axis(GamepadAxis::LeftTrigger, 1.0f);
    player.frame();
    CHECK(risen() == 0.0f);
    player.key(Key::E, false);
    player.axis(GamepadAxis::LeftTrigger, 0.525f);
    player.frame();
    CHECK(risen() == Approx(-0.5f));
    player.axis(GamepadAxis::LeftTrigger, 0.02f); // one that does not come all the way back
    player.frame();
    CHECK(risen() == 0.0f);
    CHECK(edges(player.actions.state(move)) == "");
}

TEST_CASE("game::ActionMap: a look turns by the way of the mouse and by the time of a stick")
{
    Player player;
    const ActionId look =
        player.action(player.context("game"), "Look", ActionType::Look,
                      {"Mouse.Motion", "Gamepad.RightStick",
                       "Gamepad.DpadLeft,Gamepad.DpadRight,Gamepad.DpadDown,Gamepad.DpadUp"});
    const auto turned = [&]
    {
        return player.actions.state(look).value;
    };

    // To the right and up, away from the player.
    player.input.onMouseMove(110.0f, 80.0f, 10.0f, -20.0f);
    player.frame();
    CHECK(turned().x == Approx(0.025f));
    CHECK(turned().y == Approx(0.05f));
    player.frame();
    CHECK((turned() == Vec2(0.0f)));
    CHECK(player.actions.isMouseFollowed());
    player.settings.mouseSensitivity = 2.0f;
    player.settings.invertMouseY = true;
    player.settings.invertStickY = false;
    player.input.onMouseMove(120.0f, 60.0f, 10.0f, -20.0f);
    player.frame();
    CHECK(turned().x == Approx(0.05f));
    CHECK(turned().y == Approx(-0.1f));

    // All the way: half a turn in a second, whatever the curve. The mouse has its own sensitivity.
    player.axis(GamepadAxis::RightY, -1.0f);
    player.frame();
    CHECK(turned().y == Approx(kay::math::kPi / 60.0f));
    player.settings.invertStickY = true;
    player.settings.stickSensitivity = 0.5f;
    player.frame();
    CHECK(turned().y == Approx(-kay::math::kPi / 120.0f));
    // Half the way is a quarter of the speed.
    player.settings = InputSettings{};
    player.axis(GamepadAxis::RightY, 0.0f);
    player.axis(GamepadAxis::RightX, 0.55f);
    player.frame();
    CHECK(turned().x == Approx(kay::math::kPi / 60.0f * 0.25f));
    // After a stall the view does not spin.
    player.axis(GamepadAxis::RightX, 1.0f);
    player.actions.update(player.input, player.settings, 5.0f);
    CHECK(turned().x == Approx(kay::math::kPi * 0.1f));
    player.axis(GamepadAxis::RightX, 0.0f);

    player.input.onGamepadButton(kGamepad, GamepadButton::DpadLeft, true);
    player.frame();
    CHECK(turned().x == Approx(-kay::math::kPi / 60.0f));
}

TEST_CASE("game::ActionMap: a binding with a modifier moves its action only while that is held")
{
    Player player;
    const ActionContextId game = player.context("game");
    const ActionId look = player.action(game, "Look", ActionType::Look, {"Mouse.Right+Mouse.Motion"});
    const ActionId save = player.action(game, "Save", ActionType::Button, {"LeftCtrl+S"});
    const ActionId crouch = player.action(game, "Crouch", ActionType::Button, {"LeftCtrl"});
    const ActionId move = player.action(game, "Move", ActionType::Axis2D, {"A,D,S,W"});

    player.input.onMouseMove(10.0f, 0.0f, 10.0f, 0.0f);
    player.frame();
    CHECK((player.actions.state(look).value == Vec2(0.0f)));
    CHECK_FALSE(player.actions.isMouseFollowed());
    player.input.onMouseButton(MouseButton::Right, true);
    player.input.onMouseMove(20.0f, 0.0f, 10.0f, 0.0f);
    player.frame();
    CHECK(player.actions.state(look).value.x > 0.0f);
    CHECK(player.actions.isMouseFollowed());
    player.input.onMouseButton(MouseButton::Right, false);
    player.frame();
    CHECK_FALSE(player.actions.isMouseFollowed());

    // Without it S walks; with it S is the chord's alone.
    player.key(Key::S, true);
    player.frame();
    CHECK((player.actions.state(move).value == Vec2(0.0f, -1.0f)));
    CHECK(edges(player.actions.state(save)) == "");
    player.key(Key::LeftCtrl, true); // S was already down: this does not save
    player.frame();
    CHECK(edges(player.actions.state(save)) == "");
    CHECK((player.actions.state(move).value == Vec2(0.0f)));
    CHECK(edges(player.actions.state(crouch)) == "down pressed");
    player.key(Key::S, false);
    player.frame();
    player.key(Key::S, true);
    player.frame();
    CHECK(edges(player.actions.state(save)) == "down pressed");
    player.key(Key::LeftCtrl, false);
    player.frame();
    CHECK(edges(player.actions.state(save)) == "released");
    CHECK((player.actions.state(move).value == Vec2(0.0f, -1.0f)));
}

TEST_CASE("game::ActionMap: the context with the highest priority takes what it is bound to")
{
    Player player;
    // Added in another order than that of the priorities.
    const ActionContextId camera = player.context("camera", -100);
    const ActionId fly = player.action(camera, "Move", ActionType::Axis2D, {"A,D,S,W"});
    const ActionId fast = player.action(camera, "Fast", ActionType::Button, {"LeftShift", "Space"});
    const ActionContextId menu = player.context("menu", 100, InputConsumption::All);
    const ActionId accept = player.action(menu, "Accept", ActionType::Button, {"Enter"});
    const ActionContextId game = player.context("game");
    const ActionId jump = player.action(game, "Jump", ActionType::Button, {"Space"});
    const ActionId zoom = player.action(game, "Zoom", ActionType::Button, {"LeftCtrl+W"});
    player.actions.setEnabled(menu, false);

    player.key(Key::Space, true);
    player.key(Key::W, true);
    player.frame();
    CHECK(edges(player.actions.state(jump)) == "down pressed");
    CHECK(edges(player.actions.state(fast)) == "");   // the game has Space
    CHECK(player.actions.state(fly).value.y == 1.0f); // but W only with Ctrl
    player.key(Key::LeftCtrl, true);
    player.frame();
    CHECK(player.actions.state(fly).value.y == 0.0f);
    CHECK(edges(player.actions.state(zoom)) == "");
    player.key(Key::LeftCtrl, false);

    // The menu takes everything, also what it has no use for.
    player.actions.setEnabled(menu, true);
    CHECK(player.actions.isEnabled(menu));
    player.key(Key::Enter, true);
    player.frame();
    CHECK(edges(player.actions.state(accept)) == "down pressed");
    CHECK(edges(player.actions.state(jump)) == "released");
    CHECK(player.actions.state(fly).value.y == 0.0f);

    // Closed with Space still held: that is not a jump. W moves at once.
    player.actions.setEnabled(menu, false);
    player.frame();
    CHECK(edges(player.actions.state(accept)) == "released");
    CHECK(edges(player.actions.state(jump)) == "");
    CHECK(player.actions.state(fly).value.y == 1.0f);
    player.key(Key::Space, false);
    player.frame();
    player.key(Key::Space, true);
    player.frame();
    CHECK(edges(player.actions.state(jump)) == "down pressed");

    // Without the game, Space is the camera's.
    player.actions.setEnabled(game, false);
    player.frame();
    CHECK(edges(player.actions.state(jump)) == "released");
    player.key(Key::Space, false);
    player.frame();
    player.key(Key::Space, true);
    player.frame();
    CHECK(edges(player.actions.state(jump)) == "");
    CHECK(edges(player.actions.state(fast)) == "down pressed");
}

TEST_CASE("game::ActionMap: a context that consumes nothing leaves the keys to the others")
{
    Player player;
    const ActionId first = player.action(player.context("overlay", 1, InputConsumption::None), "Show",
                                         ActionType::Button, {"Tab"});
    const ActionId second = player.action(player.context("game"), "Map", ActionType::Button, {"Tab"});
    player.key(Key::Tab, true);
    player.frame();
    CHECK(edges(player.actions.state(first)) == "down pressed");
    CHECK(edges(player.actions.state(second)) == "down pressed");
}

TEST_CASE("game::ActionMap: the keyboard and the mouse can be somebody else's")
{
    Player player;
    const ActionContextId game = player.context("game");
    const ActionId fire = player.action(game, "Fire", ActionType::Button,
                                        {"Mouse.Left", "Mouse.WheelUp", "F", "Gamepad.South"});
    const ActionId move = player.action(game, "Move", ActionType::Axis2D, {"A,D,S,W", "Gamepad.LeftStick"});
    const ActionId look = player.action(game, "Look", ActionType::Look, {"Mouse.Motion"});
    InputAccess noKeyboard;
    noKeyboard.keyboard = false;
    InputAccess noMouse;
    noMouse.mouse = false;

    player.key(Key::W, true);
    player.key(Key::F, true);
    player.frame(noKeyboard);
    CHECK((player.actions.state(move).value == Vec2(0.0f)));
    CHECK(edges(player.actions.state(fire)) == "");

    player.input.onMouseButton(MouseButton::Left, true);
    player.input.onMouseWheel(1.0f);
    player.input.onMouseMove(5.0f, 5.0f, 5.0f, 5.0f);
    player.frame(noMouse);
    CHECK(edges(player.actions.state(fire)) == "");
    CHECK((player.actions.state(look).value == Vec2(0.0f)));
    CHECK_FALSE(player.actions.isMouseFollowed());
    CHECK(player.actions.state(move).value.y == 1.0f);
    player.frame();
    CHECK(edges(player.actions.state(fire)) == ""); // the notch was not for the game

    player.input.onGamepadButton(kGamepad, GamepadButton::South, true);
    player.frame(noMouse);
    CHECK(edges(player.actions.state(fire)) == "down pressed");
}

TEST_CASE("game::ActionMap: the fixed steps see every edge once, and the whole way of a look")
{
    Player player;
    const ActionContextId game = player.context("game");
    const ActionId jump = player.action(game, "Jump", ActionType::Button, {"Space"});
    const ActionId move = player.action(game, "Move", ActionType::Axis2D, {"A,D,S,W"});
    const ActionId look = player.action(game, "Look", ActionType::Look, {"Mouse.Motion"});
    const auto step = [&]
    {
        player.actions.beginStep();
        return edges(player.actions.stepState(jump));
    };
    CHECK(step() == "");

    // Pressed in a frame without steps, and still held.
    player.key(Key::Space, true);
    player.key(Key::W, true);
    player.input.onMouseMove(10.0f, 0.0f, 10.0f, 0.0f);
    player.frame();
    player.input.onMouseMove(40.0f, 0.0f, 30.0f, 0.0f);
    player.frame();
    CHECK(step() == "down pressed");
    CHECK(player.actions.stepState(look).value.x == Approx(0.1f));
    CHECK(player.actions.stepState(move).value.y == 1.0f);
    CHECK(step() == "down"); // the second step of the same frame
    CHECK((player.actions.stepState(look).value == Vec2(0.0f)));
    CHECK(player.actions.stepState(move).value.y == 1.0f);

    player.key(Key::Space, false);
    player.frame();
    player.frame();
    CHECK(step() == "released");
    CHECK(step() == "");

    // Pressed and released between two steps, in frames of their own.
    player.key(Key::Space, true);
    player.frame();
    player.key(Key::Space, false);
    player.frame();
    CHECK(step() == "pressed released");
    CHECK(step() == "");

    // A context turned off before the step: a press that no step has seen is gone, one that was seen ends.
    player.key(Key::Space, true);
    player.input.onMouseMove(50.0f, 0.0f, 10.0f, 0.0f);
    player.frame();
    player.actions.setEnabled(game, false);
    player.frame();
    CHECK(step() == "");
    CHECK((player.actions.stepState(look).value == Vec2(0.0f)));
    player.actions.setEnabled(game, true);
    player.key(Key::Space, false);
    player.frame();
    player.key(Key::Space, true);
    player.frame();
    CHECK(step() == "down pressed");
    player.actions.setEnabled(game, false);
    player.frame();
    CHECK(step() == "released");
    CHECK((player.actions.stepState(move).value == Vec2(0.0f)));
}

TEST_CASE("game::ActionMap: the names, and an update that does not allocate")
{
    Player player;
    const ActionContextId game = player.context("game");
    const ActionId jump = player.action(game, "Jump", ActionType::Button, {"Space", "LeftCtrl+J"});
    const ActionId look =
        player.action(game, "Look", ActionType::Look, {"Mouse.Motion", "Gamepad.RightStick"});
    CHECK(player.actions.name(jump) == "game.Jump");
    CHECK((player.actions.findAction("GAME.jump") == jump));
    CHECK((player.actions.findAction("game.Look") == look));
    CHECK_FALSE(player.actions.findAction("Jump").has_value());
    CHECK((player.actions.findContext("Game") == game));
    CHECK_FALSE(player.actions.findContext("menu").has_value());
    CHECK((player.actions.context(look) == game));
    CHECK((player.actions.type(look) == ActionType::Look));
    CHECK(player.actions.actionCount() == 2);
    CHECK(player.actions.contextCount() == 1);
    CHECK(player.actions.bindings(jump).size() == 2);

    player.key(Key::Space, true);
    kay::tests::AllocationCounter counter;
    for (int frame = 0; frame < 3; ++frame)
    {
        player.frame();
        player.actions.beginStep();
    }
    counter.stop();
    CHECK(counter.count() == 0);
}
