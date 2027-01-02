// SPDX-License-Identifier: MIT
#include "kay/game/Body.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "kay/core/Assert.h"
#include "kay/core/Profile.h"
#include "kay/game/Character.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/Motion.h"
#include "kay/math/Pose.h"
#include "kay/scene/Components.h"

namespace kay::game
{
namespace
{

// How far from 1 a scale can be without the shape being made again: what is left of the rotation of a matrix.
constexpr f32 kUnitScaleTolerance = 1e-4f;

[[nodiscard]] physics::BodyPose bodyPose(const math::Pose& pose)
{
    return {pose.position, pose.rotation};
}

} // namespace

Body::~Body()
{
    if (m_id.isValid())
    {
        m_world->destroyBody(m_id);
    }
}

Body::Body(Body&& other) noexcept
    : m_world(other.m_world), m_id(std::exchange(other.m_id, {})), m_motion(other.m_motion),
      m_led(other.m_led), m_moving(other.m_moving)
{
}

Body& Body::operator=(Body&& other) noexcept
{
    std::swap(m_world, other.m_world);
    std::swap(m_id, other.m_id);
    std::swap(m_motion, other.m_motion);
    std::swap(m_led, other.m_led);
    std::swap(m_moving, other.m_moving);
    return *this;
}

void Body::setLed(bool led)
{
    if (led == m_led)
    {
        return;
    }
    m_led = led;
    m_moving = true;
    if (m_motion == physics::BodyMotion::Dynamic)
    {
        m_world->setMotion(m_id, motion());
    }
}

bool addBody(scene::World& world, physics::PhysicsWorld& physics, scene::Entity entity,
             physics::BodyDesc desc)
{
    KAY_ASSERT_MSG(world.has<scene::Transform>(entity), "Only an entity with a Transform can have a body");
    const math::Pose pose = math::poseFromMatrix(worldMatrix(world, entity));
    if (glm::any(glm::greaterThan(glm::abs(pose.scale - 1.0f), math::Vec3(kUnitScaleTolerance))))
    {
        std::optional<physics::CollisionShape> scaled = desc.shape.scaled(pose.scale);
        if (!scaled)
        {
            return false; // already logged why
        }
        desc.shape = std::move(*scaled);
    }
    desc.pose = bodyPose(pose);
    desc.userData = entity.bits();
    const physics::BodyId id = physics.createBody(desc);
    if (!id.isValid())
    {
        return false; // already logged why
    }
    // The component first: if another one was there, its body goes now.
    world.add(entity, Body(physics, id, desc.motion));
    if (desc.motion == physics::BodyMotion::Dynamic && world.parent(entity).isValid())
    {
        world.setParent(entity, {});
        world.get<scene::Transform>(entity)->set(pose.matrix());
        world.add(entity, Motion(pose));
    }
    else if (desc.motion != physics::BodyMotion::Static && !world.has<Motion>(entity))
    {
        world.add(entity, Motion(world.get<scene::Transform>(entity)->matrix()));
    }
    return true;
}

scene::Entity entityOf(u64 userData)
{
    return scene::Entity::fromBits(userData);
}

math::Mat4 worldMatrix(const scene::World& world, scene::Entity entity)
{
    math::Mat4 matrix(1.0f);
    for (scene::Entity at = entity; at.isValid(); at = world.parent(at))
    {
        const auto* const transform = world.get<scene::Transform>(at);
        if (transform == nullptr)
        {
            break; // its children are placed in the scene
        }
        const auto* const motion = world.get<Motion>(at);
        matrix = (motion != nullptr ? motion->current().matrix() : transform->matrix()) * matrix;
    }
    return matrix;
}

void teleport(scene::World& world, physics::PhysicsWorld& physics, scene::Entity entity,
              const math::Pose& place)
{
    Motion* const motion = world.get<Motion>(entity);
    KAY_ASSERT_MSG(motion != nullptr, "Only an entity with a Motion can be moved");
    motion->place(place);
    if (const Body* const body = world.get<Body>(entity);
        body != nullptr && body->motion() != physics::BodyMotion::Static)
    {
        physics.setPose(body->id(), bodyPose(math::poseFromMatrix(worldMatrix(world, entity))));
    }
}

void stepPhysics(scene::World& world, physics::PhysicsWorld& physics)
{
    KAY_PROFILE_ZONE("Physics");
    // At every step, for those that stand still too: it is what stops the ones that have just arrived.
    world.each<const Body, const Motion>(
        [&](scene::Entity entity, const Body& body, const Motion& motion)
        {
            // One that is led has no parent: once it has arrived and sleeps, there is nothing to tell it.
            const bool isAtRest = body.m_led && body.m_motion == physics::BodyMotion::Dynamic &&
                                  motion.current() == motion.previous() && !physics.isActive(body.id());
            if (body.motion() == physics::BodyMotion::Kinematic && !isAtRest)
            {
                physics.moveKinematic(body.id(), bodyPose(math::poseFromMatrix(worldMatrix(world, entity))),
                                      kStepSeconds);
            }
        });
    // After what carries them has been told where to go, and before the bodies that they push move.
    const f32 gravity = std::max(-physics.gravity().y, 0.0f);
    world.each<Character, Motion>([gravity](Character& character, Motion& motion)
                                  { character.step(motion, gravity); });
    physics.step(kStepSeconds);
    world.each<Body, Motion>(
        [&physics](Body& body, Motion& motion)
        {
            if (body.motion() != physics::BodyMotion::Dynamic)
            {
                return;
            }
            // The step in which a body falls asleep may have moved it.
            const bool moving = physics.isActive(body.id());
            if (moving || body.m_moving)
            {
                const physics::BodyPose pose = physics.pose(body.id());
                motion.move({pose.position, pose.rotation, motion.current().scale});
            }
            body.m_moving = moving;
        });
}

} // namespace kay::game
