// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "kay/core/JobSystem.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/physics/CollisionLayer.h"
#include "kay/physics/CollisionShape.h"

namespace kay::physics
{

// A body of a PhysicsWorld. That of a destroyed body is not given to another one for a long time (255 bodies
// later in the same place), and the world tells it (PhysicsWorld::contains).
struct BodyId
{
    static constexpr u32 kInvalid = 0xFFFFFFFF;
    u32 value = kInvalid;

    [[nodiscard]] constexpr bool isValid() const { return value != kInvalid; }
    [[nodiscard]] constexpr bool operator==(const BodyId&) const = default;
};

enum class BodyMotion : u8
{
    Static,    // stays where it is
    Kinematic, // goes where the game says (PhysicsWorld::moveKinematic), pushes the others and nothing stops
               // it
    Dynamic,   // moved by gravity, by impulses and by what touches it
};

// Where a body is: a body has no scale, its shape does (CollisionShape::scaled).
struct BodyPose
{
    math::Vec3 position{0.0f};
    math::Quat rotation = glm::identity<math::Quat>();

    [[nodiscard]] bool operator==(const BodyPose&) const = default;
};

struct BodyDesc
{
    CollisionShape shape;
    BodyPose pose;
    BodyMotion motion = BodyMotion::Static;
    CollisionLayer layer = CollisionLayer::Static;
    // Kilograms, for a dynamic body. 0: what its shape would weigh if it were made of water.
    f32 mass = 0.0f;
    f32 friction = 0.5f;    // 0 slides forever; two bodies in contact use the square root of the product
    f32 restitution = 0.0f; // 1 bounces back as fast as it came; two bodies in contact use the larger
    // For a dynamic body that goes its own size or more in a step, such as a ball that is thrown: the step
    // looks at all of its way, and it does not pass through a thin wall. It costs more.
    bool fast = false;
    // For a dynamic body that is already at rest where it is put, such as a chair on the floor: nothing moves
    // it, not even gravity, until something touches it, and until then a step costs nothing for it.
    bool asleep = false;
    u64 userData = 0; // of the caller: the entity, for example. The queries give it back
};

struct PhysicsWorldDesc
{
    math::Vec3 gravity{0.0f, -9.81f, 0.0f}; // m/s²
    u32 maxBodies = 8192;
    // Of the pairs of bodies whose boxes touch, and of the pairs that do touch, in one step. What does not
    // fit is left out of the step, with a warning in the log.
    u32 maxBodyPairs = 8192;
    u32 maxContacts = 4096;
    // The memory in which a step works, kept from the start. A step that needs more asks the system for it.
    u32 stepMemoryBytes = 4u << 20;
    // The least hit that PhysicsWorld::impacts tells, in N·s: half a kilogram that lands at 1 m/s.
    f32 minImpactImpulse = 0.5f;
};

// What a query met.
struct QueryHit
{
    BodyId body;
    u64 userData = 0;                    // BodyDesc::userData
    f32 distance = 0.0f;                 // meters gone before touching it
    math::Vec3 position{0.0f};           // where it was touched
    math::Vec3 normal{0.0f};             // of its surface there, unit, towards who came
    SurfaceId surface = SurfaceId::None; // what it is made of there
};

// Two bodies that have just come to touch, and how hard: for a sound, or for what breaks.
struct Impact
{
    std::array<BodyId, 2> bodies;
    std::array<u64, 2> userData{};       // BodyDesc::userData of each
    std::array<SurfaceId, 2> surfaces{}; // what each is made of there
    math::Vec3 position{0.0f};           // where, in the middle of what touches
    math::Vec3 normal{0.0f};             // of the surfaces there, unit, from the first body to the second
    f32 speed = 0.0f;                    // at which they were closing in along it, in m/s
    f32 impulse = 0.0f; // what stops them, estimated, in N·s: the heavier and the faster, the more
};

// For the debug drawing.
struct CollisionTriangle
{
    std::array<math::Vec3, 3> corners{};
    BodyMotion motion = BodyMotion::Static;
    bool active = false; // the body is moving, or has just stopped
};

struct PhysicsStats
{
    f64 stepMilliseconds = 0.0; // the last step, on the CPU: from the call to its return
    u32 bodyCount = 0;
    u32 activeBodyCount =
        0; // those that a step moves: a body that stays still for half a second falls asleep
};

// The bodies of a world and what they do to each other, on Jolt. It moves only in step, by the same time at
// every step (game::FixedStepClock): the same steps over the same bodies give the same world on the same
// program and machine, whatever the threads.
//
// Meters, kilograms, seconds, the engine's axes. The functions that change the world, step included, are for
// one thread at a time and with nobody reading; the const ones can run together on several threads.
class PhysicsWorld
{
public:
    // Needs a PhysicsLibrary, which must outlive it, like `jobs`: the steps share its threads.
    explicit PhysicsWorld(JobSystem& jobs, const PhysicsWorldDesc& desc = {});
    ~PhysicsWorld();
    PhysicsWorld(PhysicsWorld&& other) noexcept;
    PhysicsWorld& operator=(PhysicsWorld&& other) noexcept;
    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    // Not valid, after logging why, when the world is full or the shape cannot move as asked
    // (CollisionShape::canMove).
    [[nodiscard]] BodyId createBody(const BodyDesc& desc);
    void destroyBody(BodyId body);
    // Who moves it from now on: a kinematic body becomes dynamic, and awake, or the other way round, and
    // still. Not a static one, which never moves.
    void setMotion(BodyId body, BodyMotion motion);
    // False for a body that was destroyed.
    [[nodiscard]] bool contains(BodyId body) const;
    // Call it after creating many bodies, once: it arranges them so that the queries and the steps find them
    // sooner.
    void optimize();

    // Moves the world by `seconds`, 1/60 or less.
    void step(f32 seconds);
    // The hits of the last step that were hard enough (PhysicsWorldDesc::minImpactImpulse), until the next
    // one: a pair of bodies is there once, however many places of them have touched. What goes on touching,
    // as a crate that slides, hits only once. kMaxImpacts at most.
    [[nodiscard]] std::span<const Impact> impacts() const;
    static constexpr usize kMaxImpacts = 256;

    [[nodiscard]] BodyPose pose(BodyId body) const;
    // The body is at `pose` without having gone there.
    void setPose(BodyId body, const BodyPose& pose);
    // A kinematic body will be at `pose` at the end of the next step, of `seconds`, pushing what is on the
    // way. It keeps that speed: call it again at every step, with the same pose to stop.
    void moveKinematic(BodyId body, const BodyPose& pose, f32 seconds);
    [[nodiscard]] math::Vec3 linearVelocity(BodyId body) const; // m/s
    void setLinearVelocity(BodyId body, const math::Vec3& velocity);
    // Through the center of mass, in N·s: it wakes the body up.
    void addImpulse(BodyId body, const math::Vec3& impulse);
    // False for a body that sleeps, and for a static one.
    [[nodiscard]] bool isActive(BodyId body) const;
    [[nodiscard]] u64 userData(BodyId body) const;
    [[nodiscard]] math::Vec3 gravity() const; // m/s²

    // The first body of `layers` that a ray meets within `maxDistance` meters; `direction` is unit. A ray
    // that starts inside a solid shape meets it at distance 0; both sides of a mesh stop it.
    [[nodiscard]] std::optional<QueryHit> castRay(const math::Vec3& origin, const math::Vec3& direction,
                                                  f32 maxDistance, LayerMask layers = kSolidLayers) const;
    // The same for a shape that can move, from `start` along `direction`, without turning: QueryHit::distance
    // is how far it goes before touching, 0 when it touches something already.
    [[nodiscard]] std::optional<QueryHit> sweep(const CollisionShape& shape, const BodyPose& start,
                                                const math::Vec3& direction, f32 maxDistance,
                                                LayerMask layers = kSolidLayers) const;
    // Puts in `bodies`, in place of what is there, those of `layers` that `shape` touches at `pose`, each
    // once.
    void overlap(const CollisionShape& shape, const BodyPose& pose, std::vector<BodyId>& bodies,
                 LayerMask layers = kSolidLayers) const;

    // Adds to `triangles` those of the shapes of `layers` near `box`, up to `maxCount` in all.
    void collectTriangles(const math::Aabb& box, usize maxCount, std::vector<CollisionTriangle>& triangles,
                          LayerMask layers = kAllLayers) const;

    [[nodiscard]] PhysicsStats stats() const;

private:
    friend class Character;
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::physics
