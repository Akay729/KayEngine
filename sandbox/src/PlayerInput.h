// SPDX-License-Identifier: MIT
#pragma once

// What the hands of the player do in the sandbox: the actions of the free camera (game::ActionMap), those of
// who walks and those of the scene of the physics, their bindings, how the mouse and the sticks feel, and the
// section "Input" of the debug panel, which shows and changes them. The keys of the sandbox itself (F1, F2,
// F5, Space, Esc) are not actions: the main loop reads them. Compiled into the tests too (tests/sandbox/).

#include "kay/core/CVar.h"
#include "kay/core/Types.h"
#include "kay/game/ActionMap.h"
#include "kay/game/BindingsFile.h"
#include "kay/game/Character.h"
#include "kay/game/FlyCamera.h"
#include "kay/game/InputSettings.h"
#include "kay/io/FileSystem.h"
#include "kay/math/Math.h"
#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"

namespace kay::sandbox
{

class PlayerInput
{
public:
    // The bindings are those of content:/input/default.json, and, when `remembersBindings`, those that the
    // user has changed, in user:/input.json. `files` must outlive it.
    PlayerInput(const io::FileSystem& files, bool remembersBindings);
    // The variables and the commands keep its address.
    PlayerInput(const PlayerInput&) = delete;
    PlayerInput& operator=(const PlayerInput&) = delete;
    PlayerInput(PlayerInput&&) = delete;
    PlayerInput& operator=(PlayerInput&&) = delete;
    ~PlayerInput() = default;

    // The variables and the commands input.*, which must not be used after its end.
    void registerCVars(CVarRegistry& registry);
    // Reads the bindings, once content:/ is mounted. False (logged) when those of the content are wrong.
    [[nodiscard]] bool load();

    // Once per frame, `frameNanoseconds` after the last call.
    void update(const platform::Input& input, u64 frameNanoseconds, game::InputAccess access);
    [[nodiscard]] game::FlyCameraInput camera() const;
    // The actions of who walks (Player), in place of those of the free camera; off until somebody turns them
    // on.
    void enablePlayer(bool enabled);
    // How far they turn the view since the last update, in radians to the right and up.
    [[nodiscard]] math::Vec2 look() const { return m_actions.state(m_player.look).value; }
    [[nodiscard]] bool switchesView() const { return m_actions.state(m_player.switchView).pressed; }
    // Whether they ask what is in front.
    [[nodiscard]] bool interacts() const { return m_actions.state(m_player.interact).pressed; }
    // At the beginning of each step of the game, and what the player asks of the character in it, in the
    // direction of `yaw`.
    void beginStep() { m_actions.beginStep(); }
    [[nodiscard]] game::CharacterInput character(f32 yaw) const;
    // To start walking, or to stop, and to have the pointer back while walking.
    [[nodiscard]] bool togglesWalking() const { return m_actions.state(m_walk).pressed; }
    [[nodiscard]] bool togglesMouse() const { return m_actions.state(m_freeMouse).pressed; }
    // The actions of the scene of the physics (PhysicsPlayground), off until somebody turns them on: whether
    // they have been asked for since the last update.
    void enablePlayground(bool enabled) { m_actions.setEnabled(m_playground, enabled); }
    [[nodiscard]] bool throwsBall() const { return m_actions.state(m_throw).pressed; }
    [[nodiscard]] bool resetsPlayground() const { return m_actions.state(m_reset).pressed; }
    // Whether the mouse turns the camera: the pointer is then hidden, and is not ImGui's.
    [[nodiscard]] bool holdsMouse() const { return m_actions.isMouseFollowed(); }

    // The section "Input", in the current ImGui window.
    void drawPanelSection(const platform::Input& input, platform::Platform& platform);

private:
    game::InputSettings m_settings;
    game::ActionMap m_actions;
    game::FlyCameraActions m_camera;
    game::CharacterActions m_player;
    game::ActionContextId m_sandbox;
    game::ActionId m_walk;
    game::ActionId m_freeMouse;
    game::ActionContextId m_playground;
    game::ActionId m_throw;
    game::ActionId m_reset;
    game::BindingsFile m_bindings;
};

} // namespace kay::sandbox
