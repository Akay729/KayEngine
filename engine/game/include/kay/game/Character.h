// SPDX-License-Identifier: MIT
// Somebody who walks in the game: a component that turns what a player, or a program, asks for into the way
// of a physics::Character. The cameras that look through its eyes, or from behind it, are apart
// (kay/game/CharacterCameras.h).
#pragma once

#include <array>
#include <optional>
#include <span>

#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/game/ActionMap.h"
#include "kay/game/Motion.h"
#include "kay/math/Math.h"
#include "kay/physics/Character.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/physics/Surface.h"
#include "kay/scene/Entity.h"
#include "kay/scene/World.h"

namespace kay::game
{

// How it moves. The defaults are those of a person indoors.
struct CharacterMovement
{
    f32 walkSpeed = 3.0f; // meters per second
    f32 runSpeed = 5.5f;
    f32 crouchSpeed = 1.5f;
    f32 acceleration = 30.0f;    // m/s², to start, to stop and to turn on the ground
    f32 airAcceleration = 12.0f; // the same in the air
    f32 jumpHeight = 1.0f;       // meters
};

struct CharacterDesc
{
    // Its height is the one it has when it stands. addCharacter fills in where it is and its userData.
    physics::CharacterDesc body;
    f32 crouchedHeight = 1.1f;
    f32 eyesBelowTop = 0.15f; // from the top of its head, both standing and crouched
    CharacterMovement movement;
};

// What it is asked for in a step.
struct CharacterInput
{
    math::Vec2 move{0.0f}; // to the right and forward, at most 1 long
    f32 yaw = 0.0f;        // where forward is, as scene::Camera::yaw
    // Its body turns to `yaw`, also when it stands still, and not to where it goes: for who sees through its
    // eyes, so that the others see where it looks.
    bool faceForward = false;
    bool run = false;
    bool crouch = false; // it stands up again where there is room
    bool jump = false;   // true in the step in which it is asked for
};

KAY_DESCRIBED(CharacterMovement);
KAY_DESCRIBED(CharacterInput);

// All that a character goes on from: two that have the same one, with the same inputs and the same things
// around, do the same.
struct CharacterState
{
    math::Vec3 position{0.0f}; // of the feet
    math::Vec3 velocity{0.0f};
    f32 yaw = 0.0f;
    f32 height = 0.0f;
    bool onGround = false;
    bool followsGround = false;
    bool canJump = false;
    f32 airSeconds = 0.0f;
    f32 jumpSeconds = 0.0f;
    f32 fallSpeed = 0.0f;
    f32 stride = 0.0f;
};
KAY_DESCRIBED(CharacterState);

// A foot that a character puts on the ground: for the sounds, and for who listens to them.
struct Footstep
{
    math::Vec3 position{0.0f};
    physics::SurfaceId surface = physics::SurfaceId::None; // of the ground there
    f32 speed = 0.0f;     // m/s: at which it walks or, for a landing, at which it was falling
    bool landing = false; // with both feet, after a jump or a fall
};

// The actions of who moves a character, in the context "player" (content/input/default.json).
struct CharacterActions
{
    ActionContextId context{};
    ActionId move{};
    ActionId look{};
    ActionId jump{};
    ActionId crouch{};
    ActionId run{};
    ActionId interact{};   // with what is in front
    ActionId switchView{}; // from first to third person, and back
};

// Adds them to `actions`, without bindings.
[[nodiscard]] CharacterActions addCharacterActions(ActionMap& actions);
// What they ask in this step, in the direction of `yaw` (scene::Camera::yaw).
[[nodiscard]] CharacterInput characterInput(const ActionMap& actions, const CharacterActions& character,
                                            f32 yaw);

// The component of an entity that walks (addCharacter). Its Motion has the feet of the character, and turns
// towards where it goes. stepPhysics moves it, after what carries it and before the bodies that it pushes.
class Character
{
public:
    // Turned by `yaw`, as scene::Camera is.
    Character(physics::PhysicsWorld& world, const CharacterDesc& desc, f32 yaw = 0.0f);

    // Before stepPhysics, in each step: what it was asked for before goes on otherwise, but for the jump.
    void setInput(const CharacterInput& input) { setInputs({&input, 1}); }
    // The next step does all of these, one after the other, as so many steps would: none, and it stays where
    // it is. For who receives the inputs from elsewhere (CharacterCommands), and not always in time.
    void setInputs(std::span<const CharacterInput> inputs);
    static constexpr usize kMaxInputs = 4;
    // To be changed at any time.
    [[nodiscard]] CharacterMovement& movement() { return m_movement; }

    [[nodiscard]] CharacterState state() const;
    // It is as it was then. The eyes are at once where they belong.
    void restore(const CharacterState& state, Motion& motion);
    // One more step, outside of stepPhysics: nothing else moves. `gravity` is downwards, in m/s².
    void simulate(Motion& motion, const CharacterInput& input, f32 gravity);

    // Where it sees from, at `alpha` (FixedStepClock::alpha) between the last two steps. It goes smoothly
    // over the steps that the feet climb at once.
    [[nodiscard]] math::Vec3 eyes(f32 alpha) const { return glm::mix(m_previousEyes, m_eyes, alpha); }
    [[nodiscard]] bool isOnGround() const { return m_onGround; }
    [[nodiscard]] bool isCrouched() const { return m_body.height() < m_standingHeight; }
    [[nodiscard]] math::Vec3 velocity() const { return m_body.velocity(); }
    [[nodiscard]] const physics::Character& body() const { return m_body; }
    // The one of the last step, when there was one: every stretch of way, longer the faster it goes.
    [[nodiscard]] const std::optional<Footstep>& footstep() const { return m_footstep; }

private:
    friend void stepPhysics(scene::World& world, physics::PhysicsWorld& physics);

    void step(Motion& motion, f32 gravity);
    void stepOnce(Motion& motion, f32 gravity);
    // The velocity to go on with, before gravity: along the ground, or in the air.
    void walk(const physics::Ground& ground);
    [[nodiscard]] bool startsJump(const physics::Ground& ground);
    void crouch();
    // Puts a foot down, when it is time to: `landing` has the speed of a fall that has just ended, or 0.
    void putFootDown(f32 landing);
    // What the walls, the ceiling and the ground have left of the velocity asked for.
    void keepVelocity(const math::Vec3& asked);

    physics::Character m_body;
    CharacterMovement m_movement;
    std::array<CharacterInput, kMaxInputs> m_inputs{};
    usize m_inputCount = 1;
    CharacterInput m_input; // the one that is being done
    f32 m_standingHeight;
    f32 m_crouchedHeight;
    f32 m_eyesBelowTop;

    math::Vec3 m_velocity{0.0f};
    f32 m_yaw; // where it is turned
    bool m_onGround = false;
    bool m_canJump = false; // it has not jumped since it was on the ground
    f32 m_airSeconds = 0.0f;
    f32 m_jumpSeconds = 0.0f; // for which a jump that was asked for still waits for the ground
    f32 m_fallSpeed = 0.0f;   // in the last step in the air
    f32 m_stride = 0.0f;      // how much of the way to the next footstep is done, from 0 to 1
    std::optional<Footstep> m_footstep;
    f32 m_eyeHeight;        // above the feet
    f32 m_eyeOffset = 0.0f; // what is left of the steps that the feet have climbed
    math::Vec3 m_eyes{0.0f};
    math::Vec3 m_previousEyes{0.0f};
};

// Makes `entity`, which has a Transform and no parent, a character with its feet where it is, turned as it
// is.
void addCharacter(scene::World& world, physics::PhysicsWorld& physics, scene::Entity entity,
                  const CharacterDesc& desc = {});

// Where a character made of `desc` can stand under `from`, or near there: its feet. Nothing when there is no
// floor within `maxDrop` meters, or no room.
[[nodiscard]] std::optional<math::Vec3> findStandingPlace(const physics::PhysicsWorld& physics,
                                                          const physics::CharacterDesc& desc,
                                                          const math::Vec3& from, f32 maxDrop = 50.0f);

} // namespace kay::game
