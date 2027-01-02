// SPDX-License-Identifier: MIT
// The bridge between scene and physics, which do not know each other (ARCHITECTURE.md §3): a component ties
// an entity to its body, and a system of the fixed step copies where they are from one to the other.
#pragma once

#include "kay/math/Math.h"
#include "kay/math/Pose.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/scene/Entity.h"
#include "kay/scene/World.h"

namespace kay::game
{

// The component of an entity with a body in a physics::PhysicsWorld (addBody). The body goes away with the
// component, and so with the entity.
//
// Who moves whom is up to physics::BodyMotion:
// - Static: nobody. The body stays where the entity was when it got it.
// - Kinematic: the game moves the entity, with its Motion, and the body follows it, pushing what it meets.
// - Dynamic: the physics moves the body, and the entity follows it: its Motion is written by stepPhysics.
class Body
{
public:
    // Takes over `body`, which is in `world`. The world must outlive the component, and stay at its address.
    Body(physics::PhysicsWorld& world, physics::BodyId body, physics::BodyMotion motion)
        : m_world(&world), m_id(body), m_motion(motion)
    {
    }
    ~Body();
    Body(Body&& other) noexcept;
    Body& operator=(Body&& other) noexcept;
    Body(const Body&) = delete;
    Body& operator=(const Body&) = delete;

    [[nodiscard]] physics::BodyId id() const { return m_id; }
    // Who moves it now: as the program has made it, unless it is led.
    [[nodiscard]] physics::BodyMotion motion() const
    {
        return m_led && m_motion == physics::BodyMotion::Dynamic ? physics::BodyMotion::Kinematic : m_motion;
    }
    // While it is led a dynamic body follows its entity as a kinematic one does: for who knows from elsewhere
    // where it goes, as the guests of a session do.
    void setLed(bool led);
    [[nodiscard]] bool isLed() const { return m_led; }

private:
    friend void stepPhysics(scene::World& world, physics::PhysicsWorld& physics);

    physics::PhysicsWorld* m_world;
    physics::BodyId m_id;
    physics::BodyMotion m_motion;
    bool m_led = false;
    bool m_moving = true; // the physics was moving it at the last step, as far as its Motion knows
};

// Gives `entity`, which has a Transform, a body where it is now, in place of the one it may have. `desc` says
// what it is made of: its shape is in the space of the entity, whose scale enlarges it, and its pose and its
// userData are filled in here. A body that moves gives the entity a Motion too, when it has none. The physics
// moves a dynamic one in the world, not inside something else: the entity leaves its parent, without moving.
// False, after logging why, when the body cannot be made (PhysicsWorld::createBody, CollisionShape::scaled).
bool addBody(scene::World& world, physics::PhysicsWorld& physics, scene::Entity entity,
             physics::BodyDesc desc);

// The entity of a body that addBody has made, from the userData that the queries give back
// (physics::QueryHit). It can be stale, when the entity has gone since then.
[[nodiscard]] scene::Entity entityOf(u64 userData);

// Where the game has the entity in the world: as of the current step for what has a Motion, and without
// waiting for Scene::updateTransforms, which places what a frame shows.
[[nodiscard]] math::Mat4 worldMatrix(const scene::World& world, scene::Entity entity);

// Puts `entity`, which has a Motion, at `place`, relative to its parent, with its body when it has one: it is
// there without having gone there, and pushes nothing on the way.
void teleport(scene::World& world, physics::PhysicsWorld& physics, scene::Entity entity,
              const math::Pose& place);

// The system that moves the bodies by a fixed step (kStepSeconds), after beginStep and after the systems that
// move entities: the kinematic bodies go where the Motion of their entities is, then the characters
// (game::Character) go where they are asked to, and the entities of the dynamic bodies where the step has
// brought them.
void stepPhysics(scene::World& world, physics::PhysicsWorld& physics);

} // namespace kay::game
