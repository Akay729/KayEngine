// SPDX-License-Identifier: MIT
#pragma once

// Who walks in the scene of the sandbox, in place of the free camera: a game::Character that the actions of
// PlayerInput move, seen through its eyes or from behind, with a simple body to look at, and the section
// "Player" of the debug panel. Compiled into the tests too (tests/sandbox/).

#include <optional>
#include <string_view>
#include <vector>

#include "PlayerInput.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/game/Character.h"
#include "kay/game/CharacterCameras.h"
#include "kay/game/CharacterSettings.h"
#include "kay/math/Math.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/scene/Entity.h"
#include "kay/scene/Scene.h"

namespace kay::sandbox
{

class SharedGame;

enum class PlayerView : u8
{
    FirstPerson,
    ThirdPerson,
};
// "first" and "third", as --player takes them; nullopt for anything else.
[[nodiscard]] std::optional<PlayerView> parsePlayerView(std::string_view text);

// The bodies of the players, until there are models that move (v0.6): a capsule with a visor, which tells
// where it looks, as tall as game::CharacterDesc and with its feet at the origin. An asset with a mesh for
// each color, and no node.
[[nodiscard]] assets::SceneAsset makePlayerAsset();
inline constexpr u32 kPlayerColors = 4;

// The component of a character that is shown: the entity with its mesh, which is its child.
struct PlayerLook
{
    scene::Entity body;
};

class Player
{
public:
    // `mesh` is the number of the first mesh of makePlayerAsset among those that the scene draws. The game,
    // which gives the characters, the scene, which has the components of the GameLoop, the physics, the input
    // and the settings, which can change at any time, must outlive the player.
    Player(SharedGame& game, scene::Scene& scene, physics::PhysicsWorld& physics, PlayerInput& input,
           game::CharacterSettings& settings, u32 mesh);
    // The GameLoop keeps its address.
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;
    Player(Player&&) = delete;
    Player& operator=(Player&&) = delete;
    ~Player() = default;

    // Starts walking from the floor under the camera, looking where it looks. False, after logging why, when
    // nobody can stand there. On a guest of a session isWalking is true only once the host has answered.
    bool enter(PlayerView view);
    // The camera is free again, from where it is.
    void leave();
    [[nodiscard]] bool isWalking() const { return m_entity.isValid(); }
    [[nodiscard]] PlayerView view() const { return m_view; }
    // Whether the mouse is for the interface, although somebody walks (the key Tab).
    [[nodiscard]] bool isMouseFree() const { return m_mouseFree; }

    // Once per frame, after PlayerInput::update and before the steps of the game: turns the view, and does
    // what the keys ask for.
    void beginFrame();
    // In each step of the game, before those that move something.
    void step();
    // In a frame without steps because the game is paused: what the keys ask for meanwhile is not for later.
    void skipSteps();
    // After the steps of the frame: puts the camera where the character sees, at `alpha`
    // (FixedStepClock::alpha) between the last two. `seconds` is the time since the last frame.
    void endFrame(f32 alpha, f32 seconds);

    // Walks this way too, in the axes of the scene and as fast as the keys would, until it is told otherwise:
    // for who measures (--camera-move). 0 for nowhere.
    void walkTowards(const math::Vec3& direction) { m_towards = {direction.x, direction.z}; }

    // What the key "Interact" has found in the middle of the image, within kReach of the eyes; for
    // kReachSeconds after it was pressed. Until there is something to do with it, it is only shown.
    struct Reached
    {
        scene::Entity entity;
        f32 distance = 0.0f; // from the camera
    };
    static constexpr f32 kReach = 2.0f;        // meters
    static constexpr f32 kReachSeconds = 1.5f; // seconds
    [[nodiscard]] const std::optional<Reached>& reached() const { return m_reached; }

    // Where something leaves the hands of who walks, going where the camera looks; `radius` is its size. As
    // far as the arm reaches, or less when a wall is nearer.
    [[nodiscard]] math::Vec3 hand(f32 radius) const;

    // The section "Player", in the current ImGui window.
    void drawPanelSection();

private:
    // Looks at who walks now: it may be another than in the last frame, or nobody.
    void find();
    void show(PlayerView view);
    // Gives a body to the characters that must have one, and takes it from the others.
    void showCharacters(f32 alpha);
    [[nodiscard]] game::Character& character() const;
    void reach();

    SharedGame* m_game;
    scene::Scene* m_scene;
    physics::PhysicsWorld* m_physics;
    PlayerInput* m_input;
    game::CharacterSettings* m_settings;
    u32 m_mesh;
    math::Aabb m_meshBounds;

    game::CharacterDesc m_desc;
    PlayerView m_view = PlayerView::FirstPerson;
    game::ThirdPersonCamera m_behind;
    scene::Entity m_entity;              // of the character; invalid while the camera is free
    std::vector<scene::Entity> m_toShow; // working memory of showCharacters
    math::Vec3 m_eyes{0.0f};             // in the last frame
    f32 m_freeFieldOfView = 0.0f;        // of the free camera, in radians
    bool m_mouseFree = false;
    math::Vec2 m_towards{0.0f}; // walkTowards, along X and Z
    std::optional<Reached> m_reached;
    f32 m_reachedSeconds = 0.0f; // for which it is still shown
};

} // namespace kay::sandbox
