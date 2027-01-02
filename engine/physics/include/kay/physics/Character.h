// SPDX-License-Identifier: MIT
#pragma once

#include <memory>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/physics/Surface.h"

namespace kay::physics
{

struct CharacterDesc
{
    math::Vec3 position{0.0f}; // of its feet
    // Of the capsule that it is, standing along Y: the height is more than twice the radius.
    f32 radius = 0.3f;
    f32 height = 1.8f;
    f32 mass = 75.0f; // kilograms: how much it weighs on what it stands on
    // Newtons, against each dynamic body that it walks into: 300 move a crate of 60 kg on a common floor.
    f32 pushForce = 300.0f;
    // The steepest ground on which it stands and walks, in radians from the horizontal.
    f32 maxSlope = math::radians(45.0f);
    f32 maxStep = 0.3f; // the highest step that it climbs without jumping, in meters
    u64 userData = 0;   // of the caller, as BodyDesc::userData
};

// What a character has under its feet.
struct Ground
{
    enum class State : u8
    {
        Walkable,
        Steep, // more than CharacterDesc::maxSlope: it holds the character no more than a wall does
        None,  // the character is in the air
    };

    State state = State::None;
    // Of a Walkable or a Steep one.
    math::Vec3 position{0.0f};
    math::Vec3 normal{0.0f, 1.0f, 0.0f};
    math::Vec3 velocity{0.0f};           // of the body there, such as a platform, in m/s
    BodyId body;                         // it may have been destroyed since the last move
    u64 userData = 0;                    // BodyDesc::userData of that body
    SurfaceId surface = SurfaceId::None; // what it is made of there
};

// Somebody who walks in a PhysicsWorld. It is not moved by the steps of the world, as a body is: it goes
// where it is told, at once (move), sliding along the walls, climbing the steps and pushing what it can. It
// does not fall on its own either: gravity, jumps and how fast it walks are of the game (game::Character).
// The others see it as a kinematic body in the layer Character, which stops what falls on it and answers the
// queries.
class Character
{
public:
    // `world` must outlive the character.
    Character(PhysicsWorld& world, const CharacterDesc& desc);
    ~Character();
    Character(Character&& other) noexcept;
    Character& operator=(Character&& other) noexcept;
    Character(const Character&) = delete;
    Character& operator=(const Character&) = delete;

    // Goes on for `seconds` at `velocity`, as far as the world allows, and finds the ground where it arrives.
    // Before the step of the world, and after the moveKinematic of that step: what carries the character
    // then moves together with it, as long as `velocity` counts in that of the ground. Going down stairs, or
    // a slope, it stays on the ground; not when `velocity` goes up.
    void move(const math::Vec3& velocity, f32 seconds);
    // The character is at `position` without having gone there.
    void setPosition(const math::Vec3& position);
    // As if it had gone there and then done what it has: whether it followsGround too, which setPosition
    // cannot know.
    void restore(const math::Vec3& position, bool followsGround);
    // It has been on the ground since it could last stand there: going down it stays on it.
    [[nodiscard]] bool followsGround() const;
    // Bends down, or stands up again, with its feet where they are. False when there is no room for the new
    // height: it stays as it is.
    [[nodiscard]] bool setHeight(f32 height);

    [[nodiscard]] math::Vec3 position() const; // of its feet
    [[nodiscard]] f32 height() const;
    [[nodiscard]] f32 radius() const;
    // How fast it has really gone in the last move, in m/s: 0 against a wall. A step that it climbs counts.
    [[nodiscard]] math::Vec3 velocity() const;
    [[nodiscard]] Ground ground() const;
    // The body that the others see.
    [[nodiscard]] BodyId body() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::physics
