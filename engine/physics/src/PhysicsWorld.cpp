// SPDX-License-Identifier: MIT
#include "kay/physics/PhysicsWorld.h"

#include <algorithm>
#include <utility>

#include "Jolt.h"
#include "JoltJobs.h"
#include "LayerFilters.h"
#include "ShapeImpl.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"

namespace kay::physics
{
namespace
{

[[nodiscard]] JPH::BodyID toJolt(BodyId body)
{
    return JPH::BodyID(body.value);
}

[[nodiscard]] BodyId fromJolt(const JPH::BodyID& body)
{
    return {body.GetIndexAndSequenceNumber()};
}

[[nodiscard]] JPH::EMotionType toJolt(BodyMotion motion)
{
    switch (motion)
    {
        case BodyMotion::Static:
            return JPH::EMotionType::Static;
        case BodyMotion::Kinematic:
            return JPH::EMotionType::Kinematic;
        case BodyMotion::Dynamic:
            return JPH::EMotionType::Dynamic;
    }
    KAY_UNREACHABLE();
}

[[nodiscard]] BodyMotion fromJolt(JPH::EMotionType motion)
{
    switch (motion)
    {
        case JPH::EMotionType::Static:
            return BodyMotion::Static;
        case JPH::EMotionType::Kinematic:
            return BodyMotion::Kinematic;
        case JPH::EMotionType::Dynamic:
            return BodyMotion::Dynamic;
    }
    KAY_UNREACHABLE();
}

// Of a surface met by something that goes along `direction`: a mesh met from behind has it on the other side.
[[nodiscard]] math::Vec3 facing(const math::Vec3& normal, const math::Vec3& direction)
{
    return glm::dot(normal, direction) > 0.0f ? -normal : normal;
}

// The bodies of an overlap, each once: Jolt gives the contacts of a body one after the other.
class BodyCollector final : public JPH::CollideShapeCollector
{
public:
    explicit BodyCollector(std::vector<BodyId>& bodies) : m_bodies(&bodies) {}

    void AddHit(const JPH::CollideShapeResult& result) override
    {
        const BodyId body = fromJolt(result.mBodyID2);
        if (m_bodies->empty() || m_bodies->back() != body)
        {
            m_bodies->push_back(body);
        }
    }

private:
    std::vector<BodyId>* m_bodies;
};

// The triangles of the shapes near a box, which come one shape at a time and in blocks.
class TriangleCollector final : public JPH::TransformedShapeCollector
{
public:
    TriangleCollector(const JPH::AABox& box, usize maxCount, std::vector<CollisionTriangle>& triangles)
        : m_box(box), m_maxCount(maxCount), m_triangles(&triangles)
    {
    }

    // Before the shapes of `body`.
    void OnBody(const JPH::Body& body) override
    {
        m_motion = fromJolt(body.GetMotionType());
        m_active = body.IsActive();
    }

    void AddHit(const JPH::TransformedShape& shape) override
    {
        JPH::Shape::GetTrianglesContext context;
        shape.GetTrianglesStart(context, m_box, JPH::RVec3::sZero());
        std::array<JPH::Float3, usize{3} * kBlock> corners;
        while (const int count = shape.GetTrianglesNext(context, kBlock, corners.data()))
        {
            for (usize index = 0; index < static_cast<usize>(count); ++index)
            {
                if (m_triangles->size() >= m_maxCount)
                {
                    ForceEarlyOut();
                    return;
                }
                CollisionTriangle& triangle = m_triangles->emplace_back();
                for (usize corner = 0; corner < 3; ++corner)
                {
                    triangle.corners[corner] = physics::fromJolt(corners[index * 3 + corner]);
                }
                triangle.motion = m_motion;
                triangle.active = m_active;
            }
        }
    }

private:
    static constexpr int kBlock = 4 * JPH::Shape::cGetTrianglesMinTrianglesRequested;

    JPH::AABox m_box;
    usize m_maxCount;
    std::vector<CollisionTriangle>* m_triangles;
    BodyMotion m_motion = BodyMotion::Static;
    bool m_active = false;
};

} // namespace

struct PhysicsWorld::Impl
{
    Impl(JobSystem& jobSystem, const PhysicsWorldDesc& desc)
        : stepMemory(desc.stepMemoryBytes), jobs(jobSystem)
    {
        system.Init(desc.maxBodies, 0, desc.maxBodyPairs, desc.maxContacts, treeOfLayer, layerTouchesTree,
                    layerTouchesLayer);
        system.SetGravity(physics::toJolt(desc.gravity));
    }

    // Without locks: the header says who can call what together (PhysicsWorld).
    [[nodiscard]] JPH::BodyInterface& bodies() { return system.GetBodyInterfaceNoLock(); }
    [[nodiscard]] const JPH::Body& body(BodyId id) const
    {
        const JPH::Body* const body = system.GetBodyLockInterfaceNoLock().TryGetBody(toJolt(id));
        KAY_ASSERT_MSG(body != nullptr, "No body {:#x} in this world", id.value);
        return *body;
    }

    // Jolt keeps references to the three of them.
    TreeOfLayer treeOfLayer;
    LayerTouchesTree layerTouchesTree;
    LayerTouchesLayer layerTouchesLayer;
    JPH::TempAllocatorImplWithMallocFallback stepMemory;
    JoltJobs jobs;
    JPH::PhysicsSystem system;
    f64 stepMilliseconds = 0.0;
    // What the steps have already complained about, so that the log says it once.
    JPH::EPhysicsUpdateError reported = JPH::EPhysicsUpdateError::None;
};

PhysicsWorld::PhysicsWorld(JobSystem& jobs, const PhysicsWorldDesc& desc)
{
    KAY_ASSERT_MSG(JPH::Factory::sInstance != nullptr, "A PhysicsWorld needs a PhysicsLibrary");
    m_impl = std::make_unique<Impl>(jobs, desc);
}

PhysicsWorld::~PhysicsWorld() = default;
PhysicsWorld::PhysicsWorld(PhysicsWorld&& other) noexcept = default;
PhysicsWorld& PhysicsWorld::operator=(PhysicsWorld&& other) noexcept = default;

BodyId PhysicsWorld::createBody(const BodyDesc& desc)
{
    KAY_ASSERT_MSG(desc.shape.isValid(), "A body needs a shape");
    if (desc.motion != BodyMotion::Static && !desc.shape.canMove())
    {
        logError("A body that moves cannot have a mesh for its shape: it needs a convex one");
        return {};
    }
    JPH::BodyCreationSettings settings(desc.shape.m_impl->shape, physics::toJolt(desc.pose.position),
                                       physics::toJolt(desc.pose.rotation), toJolt(desc.motion),
                                       physics::toJolt(desc.layer));
    settings.mUserData = desc.userData;
    settings.mFriction = desc.friction;
    settings.mRestitution = desc.restitution;
    settings.mMotionQuality = desc.fast ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;
    settings.mIsSensor = desc.layer == CollisionLayer::Trigger;
    if (desc.mass > 0.0f)
    {
        settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
        settings.mMassPropertiesOverride.mMass = desc.mass;
    }
    const JPH::BodyID body = m_impl->bodies().CreateAndAddBody(
        settings,
        desc.motion == BodyMotion::Dynamic ? JPH::EActivation::Activate : JPH::EActivation::DontActivate);
    if (body.IsInvalid())
    {
        logError("The physics world is full: {} bodies", m_impl->system.GetMaxBodies());
        return {};
    }
    return fromJolt(body);
}

void PhysicsWorld::destroyBody(BodyId body)
{
    KAY_ASSERT_MSG(contains(body), "No body {:#x} in this world", body.value);
    m_impl->bodies().RemoveBody(toJolt(body));
    m_impl->bodies().DestroyBody(toJolt(body));
}

bool PhysicsWorld::contains(BodyId body) const
{
    return body.isValid() && m_impl->system.GetBodyLockInterfaceNoLock().TryGetBody(toJolt(body)) != nullptr;
}

void PhysicsWorld::optimize()
{
    KAY_PROFILE_ZONE("Optimize the physics world");
    m_impl->system.OptimizeBroadPhase();
}

void PhysicsWorld::step(f32 seconds)
{
    KAY_PROFILE_ZONE("Physics step");
    const Stopwatch stopwatch;
    const JPH::EPhysicsUpdateError errors =
        m_impl->system.Update(seconds, 1, &m_impl->stepMemory, &m_impl->jobs);
    m_impl->stepMilliseconds = stopwatch.elapsedMilliseconds();

    const auto complain = [&](JPH::EPhysicsUpdateError error, const char* what)
    {
        if ((errors & error) != JPH::EPhysicsUpdateError::None &&
            (m_impl->reported & error) == JPH::EPhysicsUpdateError::None)
        {
            m_impl->reported |= error;
            logWarn("Too many {} in a step of the physics: some were left out", what);
        }
    };
    complain(JPH::EPhysicsUpdateError::BodyPairCacheFull, "pairs of bodies (PhysicsWorldDesc::maxBodyPairs)");
    complain(JPH::EPhysicsUpdateError::ManifoldCacheFull, "contacts (PhysicsWorldDesc::maxContacts)");
    complain(JPH::EPhysicsUpdateError::ContactConstraintsFull, "contacts (PhysicsWorldDesc::maxContacts)");
}

BodyPose PhysicsWorld::pose(BodyId body) const
{
    const JPH::Body& found = m_impl->body(body);
    return {physics::fromJolt(found.GetPosition()), physics::fromJolt(found.GetRotation())};
}

void PhysicsWorld::setPose(BodyId body, const BodyPose& pose)
{
    KAY_ASSERT(contains(body));
    m_impl->bodies().SetPositionAndRotation(toJolt(body), physics::toJolt(pose.position),
                                            physics::toJolt(pose.rotation), JPH::EActivation::Activate);
}

void PhysicsWorld::moveKinematic(BodyId body, const BodyPose& pose, f32 seconds)
{
    KAY_ASSERT_MSG(m_impl->body(body).IsKinematic(), "Only a kinematic body goes where it is told");
    m_impl->bodies().MoveKinematic(toJolt(body), physics::toJolt(pose.position),
                                   physics::toJolt(pose.rotation), seconds);
}

math::Vec3 PhysicsWorld::linearVelocity(BodyId body) const
{
    return physics::fromJolt(m_impl->body(body).GetLinearVelocity());
}

void PhysicsWorld::setLinearVelocity(BodyId body, const math::Vec3& velocity)
{
    KAY_ASSERT_MSG(!m_impl->body(body).IsStatic(), "A static body has no velocity");
    m_impl->bodies().SetLinearVelocity(toJolt(body), physics::toJolt(velocity));
}

void PhysicsWorld::addImpulse(BodyId body, const math::Vec3& impulse)
{
    KAY_ASSERT_MSG(m_impl->body(body).IsDynamic(), "Only a dynamic body feels an impulse");
    m_impl->bodies().AddImpulse(toJolt(body), physics::toJolt(impulse));
}

bool PhysicsWorld::isActive(BodyId body) const
{
    return m_impl->body(body).IsActive();
}

u64 PhysicsWorld::userData(BodyId body) const
{
    return m_impl->body(body).GetUserData();
}

std::optional<QueryHit> PhysicsWorld::castRay(const math::Vec3& origin, const math::Vec3& direction,
                                              f32 maxDistance, LayerMask layers) const
{
    const JPH::RRayCast ray(physics::toJolt(origin), physics::toJolt(direction * maxDistance));
    JPH::RayCastResult result;
    if (!m_impl->system.GetNarrowPhaseQueryNoLock().CastRay(ray, result, MaskTreeFilter(layers),
                                                            MaskLayerFilter(layers)))
    {
        return std::nullopt;
    }
    const JPH::Body& body = m_impl->body(fromJolt(result.mBodyID));
    const JPH::Vec3 point = ray.GetPointOnRay(result.mFraction);
    QueryHit hit;
    hit.body = fromJolt(result.mBodyID);
    hit.userData = body.GetUserData();
    hit.distance = result.mFraction * maxDistance;
    hit.position = physics::fromJolt(point);
    hit.normal =
        facing(physics::fromJolt(body.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point)), direction);
    return hit;
}

std::optional<QueryHit> PhysicsWorld::sweep(const CollisionShape& shape, const BodyPose& start,
                                            const math::Vec3& direction, f32 maxDistance,
                                            LayerMask layers) const
{
    KAY_ASSERT_MSG(shape.canMove(), "Only a convex shape can be swept");
    const JPH::RShapeCast cast = JPH::RShapeCast::sFromWorldTransform(
        shape.m_impl->shape, JPH::Vec3::sOne(),
        JPH::RMat44::sRotationTranslation(physics::toJolt(start.rotation), physics::toJolt(start.position)),
        physics::toJolt(direction * maxDistance));
    JPH::ShapeCastSettings settings;
    settings.mBackFaceModeTriangles = JPH::EBackFaceMode::CollideWithBackFaces;
    // The contact points come back relative to this place, near which their numbers are more exact.
    const JPH::RVec3 base = cast.mCenterOfMassStart.GetTranslation();
    JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;
    m_impl->system.GetNarrowPhaseQueryNoLock().CastShape(cast, settings, base, collector,
                                                         MaskTreeFilter(layers), MaskLayerFilter(layers));
    if (!collector.HadHit())
    {
        return std::nullopt;
    }
    const JPH::ShapeCastResult& result = collector.mHit;
    QueryHit hit;
    hit.body = fromJolt(result.mBodyID2);
    hit.userData = m_impl->body(hit.body).GetUserData();
    hit.distance = result.mFraction * maxDistance;
    hit.position = physics::fromJolt(base + result.mContactPointOn2);
    // The axis goes from the shape into the body.
    hit.normal = physics::fromJolt((-result.mPenetrationAxis).NormalizedOr(physics::toJolt(-direction)));
    return hit;
}

void PhysicsWorld::overlap(const CollisionShape& shape, const BodyPose& pose, std::vector<BodyId>& bodies,
                           LayerMask layers) const
{
    KAY_ASSERT_MSG(shape.canMove(), "Only a convex shape can look for what it touches");
    bodies.clear();
    const JPH::RMat44 transform =
        JPH::RMat44::sRotationTranslation(physics::toJolt(pose.rotation), physics::toJolt(pose.position))
            .PreTranslated(shape.m_impl->shape->GetCenterOfMass());
    JPH::CollideShapeSettings settings;
    settings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
    BodyCollector collector(bodies);
    m_impl->system.GetNarrowPhaseQueryNoLock().CollideShape(shape.m_impl->shape, JPH::Vec3::sOne(), transform,
                                                            settings, transform.GetTranslation(), collector,
                                                            MaskTreeFilter(layers), MaskLayerFilter(layers));
}

void PhysicsWorld::collectTriangles(const math::Aabb& box, usize maxCount,
                                    std::vector<CollisionTriangle>& triangles, LayerMask layers) const
{
    KAY_PROFILE_ZONE("Collect the collision triangles");
    TriangleCollector collector(physics::toJolt(box), maxCount, triangles);
    m_impl->system.GetNarrowPhaseQueryNoLock().CollectTransformedShapes(
        physics::toJolt(box), collector, MaskTreeFilter(layers), MaskLayerFilter(layers));
}

PhysicsStats PhysicsWorld::stats() const
{
    PhysicsStats stats;
    stats.stepMilliseconds = m_impl->stepMilliseconds;
    stats.bodyCount = m_impl->system.GetNumBodies();
    stats.activeBodyCount = m_impl->system.GetNumActiveBodies(JPH::EBodyType::RigidBody);
    return stats;
}

} // namespace kay::physics
