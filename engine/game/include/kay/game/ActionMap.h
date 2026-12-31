// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <bitset>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"
#include "kay/game/InputBinding.h"
#include "kay/game/InputSettings.h"
#include "kay/math/Math.h"
#include "kay/platform/Input.h"

namespace kay::game
{

// Handles of an ActionMap.
enum class ActionContextId : u32
{
};
enum class ActionId : u32
{
};

// What a context leaves of the keys, the buttons and the axes to the contexts with a lower priority.
enum class InputConsumption : u8
{
    None,  // everything
    Bound, // all but those bound to its actions; those of a chord (LeftCtrl+S) only while the chord is held
    All,   // nothing: a menu
};

struct ActionContextDesc
{
    std::string_view name; // letters, digits and '_'
    i32 priority = 0;      // the highest reads the input first; the first added, among equals
    InputConsumption consumes = InputConsumption::Bound;
    bool enabled = true;
};

// An action at one moment.
struct ActionState
{
    // Of a Button. An action pressed and released between two moments has both edges, and is not down.
    bool down = false;
    bool pressed = false;
    bool released = false;
    // Axis1D: in x, from -1 to 1. Axis2D: x to the right and y up, at most 1 long. Look: how far to turn, in
    // radians, to the right and up. 0 for a Button.
    math::Vec2 value{0.0f};
};

// The devices that the actions can read. The others are for somebody else, such as a debug panel under the
// pointer: their keys count as released.
struct InputAccess
{
    bool keyboard = true;
    bool mouse = true;
};

// What the game reads in place of keys and buttons: actions with a name, such as "Jump" and "Move", which any
// number of bindings move (InputBinding). The program declares them, in groups that it turns on and off
// (contexts: the game, a menu, the camera for debugging); which keys move them is data (BindingsFile).
//
//     ActionMap actions;
//     const ActionContextId game = actions.addContext({.name = "game"});
//     const ActionId jump = actions.addAction(game, "Jump", ActionType::Button);
//     // every frame, after Platform::pumpEvents:
//     actions.update(input, settings, frameSeconds);
//     // in each fixed step, and in whatever the step calls:
//     actions.beginStep();
//     if (actions.stepState(jump).pressed) { ... }
//
// What runs once per frame, as a camera, reads `state`. What runs in fixed steps reads `stepState`: a frame
// may have no step, or several, and there an edge is seen by one step, the first to come, and so is the way
// that a Look has turned.
//
// A Button goes down when its key does, not when the context is turned on with the key already held: the key
// that closes a menu does not also shoot. An axis follows the keys as they are.
class ActionMap
{
public:
    static constexpr usize kMaxBindings = 16; // of an action

    // A name that is taken, or not valid, is a programming error (assert).
    ActionContextId addContext(const ActionContextDesc& desc);
    ActionId addAction(ActionContextId context, std::string_view name, ActionType type);

    // Takes effect at the next update. The actions of a context that is turned off are released.
    void setEnabled(ActionContextId context, bool enabled);
    [[nodiscard]] bool isEnabled(ActionContextId context) const;

    // At most kMaxBindings, each for an action of this type (`fits`; assert). A Button that is down is
    // released at the next update.
    void setBindings(ActionId action, std::vector<InputBinding> bindings);
    [[nodiscard]] std::span<const InputBinding> bindings(ActionId action) const;

    // Once per frame. `seconds` is the real time since the last call, by which sticks and keys turn a Look.
    // It does not allocate.
    void update(const platform::Input& input, const InputSettings& settings, f32 seconds,
                InputAccess access = {});
    [[nodiscard]] const ActionState& state(ActionId action) const;

    // At the beginning of each fixed step.
    void beginStep();
    [[nodiscard]] const ActionState& stepState(ActionId action) const;

    // Whether an action followed the movement of the mouse at the last update: while it does, the program
    // hides the pointer and holds it in the window (Window::setRelativeMouseMode).
    [[nodiscard]] bool isMouseFollowed() const { return m_mouseFollowed; }

    // The actions, in the order in which they were added: their ids go from 0 to this.
    [[nodiscard]] u32 actionCount() const { return static_cast<u32>(m_actions.size()); }
    [[nodiscard]] ActionType type(ActionId action) const;
    // "camera.Move": the context and the action, as they are in the console.
    [[nodiscard]] const std::string& name(ActionId action) const;
    [[nodiscard]] ActionContextId context(ActionId action) const;
    [[nodiscard]] u32 contextCount() const { return static_cast<u32>(m_contexts.size()); }
    [[nodiscard]] const std::string& name(ActionContextId context) const;
    // By name, upper and lower case being the same.
    [[nodiscard]] std::optional<ActionContextId> findContext(std::string_view name) const;
    [[nodiscard]] std::optional<ActionId> findAction(std::string_view name) const;

private:
    // Every InputSource has a place in a set of them.
    static constexpr u32 kFirstMouseButton = platform::kKeyCount;
    static constexpr u32 kFirstGamepadButton = kFirstMouseButton + platform::kMouseButtonCount;
    static constexpr u32 kFirstOther = kFirstGamepadButton + platform::kGamepadButtonCount;
    static constexpr u32 kSourceCount = kFirstOther + 7; // wheel, motion, triggers, sticks
    using SourceSet = std::bitset<kSourceCount>;
    [[nodiscard]] static u32 indexOf(const InputSource& source);

    struct Context
    {
        std::string name;
        i32 priority = 0;
        InputConsumption consumes = InputConsumption::Bound;
        bool enabled = true;
        std::vector<ActionId> actions;
    };

    struct Action
    {
        std::string name;
        ActionContextId context{};
        ActionType type = ActionType::Button;
        std::vector<InputBinding> bindings;
        std::bitset<kMaxBindings> held; // the bindings that keep a Button down
        ActionState frame;
        ActionState step;
        // Since the last step.
        bool pendingPressed = false;
        bool pendingReleased = false;
        math::Vec2 pendingLook{0.0f};
    };

    // What the bindings of a context read, in one update.
    struct Frame
    {
        const platform::Input* input = nullptr;
        const InputSettings* settings = nullptr;
        f32 seconds = 0.0f;
        SourceSet taken;   // by the contexts before, or by somebody else
        SourceSet chorded; // by the chords of this context that are held
    };

    // A trigger as a button: pressed halfway, and released a little before that, so that a finger that
    // trembles there does not press it twice.
    struct Trigger
    {
        bool down = false;
        bool pressed = false;
        bool released = false;
    };
    static constexpr f32 kTriggerPressed = 0.5f;
    static constexpr f32 kTriggerReleased = 0.4f;
    // Of the wheel, still to be given to the actions: one per frame. A wheel that spins freely does not go on
    // for long after the hand has stopped it.
    static constexpr f32 kMaxWheelNotches = 4.0f;

    void updateTriggers(const platform::Input& input);
    void updateWheel(f32 delta);
    // Leaves the sources of the chords that are held to them, within `context`.
    void findChords(const Context& context, Frame& frame) const;
    // Takes away from the contexts that follow what `context` consumes.
    void consume(const Context& context, Frame& frame) const;
    void updateButton(Action& action, const Frame& frame);
    void updateAxis(Action& action, const Frame& frame);
    // Whether the modifier of `binding`, if it has one, is held.
    [[nodiscard]] bool isActive(const InputBinding& binding, const Frame& frame) const;
    // Whether the source at `index` of `binding` is there for it.
    [[nodiscard]] static bool isFree(const InputBinding& binding, usize index, const Frame& frame);
    // How far the source at `index` of `binding` is pressed, from 0 to 1.
    [[nodiscard]] f32 amount(const InputBinding& binding, usize index, const Frame& frame) const;
    [[nodiscard]] bool isDown(const InputSource& source, const platform::Input& input) const;
    [[nodiscard]] bool wasPressed(const InputSource& source, const platform::Input& input) const;
    [[nodiscard]] bool wasReleased(const InputSource& source, const platform::Input& input) const;

    [[nodiscard]] Context& at(ActionContextId context);
    [[nodiscard]] const Context& at(ActionContextId context) const;
    [[nodiscard]] Action& at(ActionId action);
    [[nodiscard]] const Action& at(ActionId action) const;

    std::vector<Context> m_contexts;
    std::vector<ActionContextId> m_order; // of the contexts, by priority
    std::vector<Action> m_actions;
    std::array<Trigger, 2> m_triggers;
    f32 m_wheel = 0.0f;   // positive away from the player
    i32 m_wheelNotch = 0; // of this frame: 1 up, -1 down
    bool m_mouseFollowed = false;
};

} // namespace kay::game
