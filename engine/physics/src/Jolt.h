// SPDX-License-Identifier: MIT
#pragma once

// Every header of Jolt that this module uses, and what turns the engine's vectors into Jolt's: only the files
// of the module include it. They are all here because <Jolt/Jolt.h> must come first, whatever the order of
// the includes of a file.

// clang-format off
#include <Jolt/Jolt.h>
// clang-format on

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/FixedSizeFreeList.h>
#include <Jolt/Core/IssueReporting.h>
#include <Jolt/Core/JobSystemWithBarrier.h>
#include <Jolt/Core/Reference.h>
#include <Jolt/Core/StreamIn.h>
#include <Jolt/Core/StreamOut.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/UnorderedSet.h>
#include <Jolt/Geometry/AABox.h>
#include <Jolt/Math/Float3.h>
#include <Jolt/Math/Quat.h>
#include <Jolt/Math/Vec3.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/EstimateCollisionResponse.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/PhysicsMaterial.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/TransformedShape.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include "kay/math/Bounds.h"
#include "kay/math/Math.h"

namespace kay::physics
{

[[nodiscard]] inline JPH::Vec3 toJolt(const math::Vec3& vector)
{
    return {vector.x, vector.y, vector.z};
}

// Of unit length again: Jolt wants it more exact than what is left after a few products.
[[nodiscard]] inline JPH::Quat toJolt(const math::Quat& rotation)
{
    return JPH::Quat(rotation.x, rotation.y, rotation.z, rotation.w).Normalized();
}

[[nodiscard]] inline JPH::AABox toJolt(const math::Aabb& box)
{
    return {toJolt(box.min), toJolt(box.max)};
}

[[nodiscard]] inline math::Vec3 fromJolt(JPH::Vec3Arg vector)
{
    return {vector.GetX(), vector.GetY(), vector.GetZ()};
}

[[nodiscard]] inline math::Vec3 fromJolt(const JPH::Float3& vector)
{
    return {vector.x, vector.y, vector.z};
}

[[nodiscard]] inline math::Quat fromJolt(JPH::QuatArg rotation)
{
    return {rotation.GetW(), rotation.GetX(), rotation.GetY(), rotation.GetZ()};
}

} // namespace kay::physics
