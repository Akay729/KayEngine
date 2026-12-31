// SPDX-License-Identifier: MIT
#include "kay/physics/CollisionShape.h"

#include <algorithm>
#include <cstring>
#include <string_view>
#include <utility>

#include "Jolt.h"
#include "ShapeImpl.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"

namespace kay::physics
{
namespace
{

class ByteWriter final : public JPH::StreamOut
{
public:
    explicit ByteWriter(std::vector<std::byte>& bytes) : m_bytes(&bytes) {}

    void WriteBytes(const void* data, size_t count) override
    {
        const auto* const first = static_cast<const std::byte*>(data);
        m_bytes->insert(m_bytes->end(), first, first + count);
    }
    [[nodiscard]] bool IsFailed() const override { return false; }

private:
    std::vector<std::byte>* m_bytes;
};

class ByteReader final : public JPH::StreamIn
{
public:
    explicit ByteReader(std::span<const std::byte> bytes) : m_rest(bytes) {}

    void ReadBytes(void* data, size_t count) override
    {
        if (count > m_rest.size() || m_failed)
        {
            // Jolt looks at IsEOF after reading: until then it must find numbers, not what was in its memory.
            std::memset(data, 0, count);
            m_failed = true;
            return;
        }
        if (count > 0)
        {
            std::memcpy(data, m_rest.data(), count);
            m_rest = m_rest.subspan(count);
        }
    }
    [[nodiscard]] bool IsEOF() const override { return m_failed; }
    [[nodiscard]] bool IsFailed() const override { return m_failed; }

private:
    std::span<const std::byte> m_rest;
    bool m_failed = false;
};

void assertLibrary()
{
    KAY_ASSERT_MSG(JPH::Factory::sInstance != nullptr, "A CollisionShape needs a PhysicsLibrary");
}

// Jolt's result, or nothing after logging `what` failed.
JPH::RefConst<JPH::Shape> checked(const JPH::Shape::ShapeResult& result, std::string_view what)
{
    if (result.HasError())
    {
        logError("{}: {}", what, result.GetError().c_str());
        return {};
    }
    if (result.Get() == nullptr)
    {
        logError("{}: there is none", what);
    }
    return result.Get();
}

// Jolt keeps a number of ours in each shape, and in each triangle of a mesh.
template <typename Shape>
[[nodiscard]] Shape* madeOf(Shape* shape, SurfaceId surface)
{
    shape->SetUserData(static_cast<u32>(surface));
    return shape;
}

} // namespace

SurfaceId surfaceOf(const JPH::Shape& shape, const JPH::SubShapeID& part)
{
    JPH::SubShapeID rest;
    const JPH::Shape* const leaf = shape.GetLeafShape(part, rest);
    if (leaf == nullptr)
    {
        return SurfaceId::None;
    }
    if (leaf->GetSubType() == JPH::EShapeSubType::Mesh)
    {
        return SurfaceId{static_cast<const JPH::MeshShape*>(leaf)->GetTriangleUserData(rest)};
    }
    return SurfaceId{static_cast<u32>(leaf->GetUserData())};
}

CollisionShape::CollisionShape() = default;
CollisionShape::~CollisionShape() = default;
CollisionShape::CollisionShape(const CollisionShape&) = default;
CollisionShape& CollisionShape::operator=(const CollisionShape&) = default;
CollisionShape::CollisionShape(CollisionShape&&) noexcept = default;
CollisionShape& CollisionShape::operator=(CollisionShape&&) noexcept = default;

CollisionShape::CollisionShape(std::shared_ptr<const Impl> impl) : m_impl(std::move(impl)) {}

CollisionShape CollisionShape::box(const math::Vec3& halfExtents, const math::Vec3& center, SurfaceId surface)
{
    assertLibrary();
    const math::Vec3 half = glm::max(halfExtents, math::Vec3(kMinHalfExtent));
    // The edges of a box are rounded by this much, which makes the collisions cheaper: never more than it
    // has.
    const f32 radius = std::min(JPH::cDefaultConvexRadius, 0.5f * std::min({half.x, half.y, half.z}));
    JPH::RefConst<JPH::Shape> shape = madeOf(new JPH::BoxShape(toJolt(half), radius), surface);
    if (center != math::Vec3(0.0f))
    {
        shape = new JPH::RotatedTranslatedShape(toJolt(center), JPH::Quat::sIdentity(), shape);
    }
    return CollisionShape(std::make_shared<const Impl>(Impl{std::move(shape)}));
}

CollisionShape CollisionShape::sphere(f32 radius, SurfaceId surface)
{
    assertLibrary();
    KAY_ASSERT(radius > 0.0f);
    return CollisionShape(std::make_shared<const Impl>(Impl{madeOf(new JPH::SphereShape(radius), surface)}));
}

CollisionShape CollisionShape::capsule(f32 radius, f32 halfHeight, SurfaceId surface)
{
    assertLibrary();
    KAY_ASSERT(radius > 0.0f && halfHeight > 0.0f);
    return CollisionShape(
        std::make_shared<const Impl>(Impl{madeOf(new JPH::CapsuleShape(halfHeight, radius), surface)}));
}

std::optional<CollisionShape> CollisionShape::convexHull(std::span<const math::Vec3> points, f32 tolerance,
                                                         SurfaceId surface)
{
    KAY_PROFILE_ZONE("Convex hull");
    assertLibrary();
    KAY_ASSERT(tolerance > 0.0f);
    JPH::Array<JPH::Vec3> corners;
    corners.reserve(points.size());
    for (const math::Vec3& point : points)
    {
        corners.push_back(toJolt(point));
    }
    JPH::ConvexHullShapeSettings settings(corners);
    settings.mHullTolerance = tolerance;
    settings.mUserData = static_cast<u32>(surface);
    JPH::RefConst<JPH::Shape> shape = checked(settings.Create(), "Cannot make a convex hull");
    if (shape == nullptr)
    {
        return std::nullopt;
    }
    return CollisionShape(std::make_shared<const Impl>(Impl{std::move(shape)}));
}

std::optional<CollisionShape> CollisionShape::mesh(std::span<const math::Vec3> positions,
                                                   std::span<const u32> indices,
                                                   std::span<const SurfaceId> surfaces)
{
    KAY_PROFILE_ZONE("Collision mesh");
    assertLibrary();
    KAY_ASSERT(indices.size() % 3 == 0);
    KAY_ASSERT_MSG(surfaces.empty() || surfaces.size() == indices.size() / 3,
                   "One surface for each triangle");
    JPH::VertexList vertices;
    vertices.reserve(positions.size());
    for (const math::Vec3& position : positions)
    {
        vertices.push_back(JPH::Float3(position.x, position.y, position.z));
    }
    JPH::IndexedTriangleList triangles;
    triangles.reserve(indices.size() / 3);
    for (usize index = 0; index + 2 < indices.size(); index += 3)
    {
        KAY_ASSERT(std::max({indices[index], indices[index + 1], indices[index + 2]}) < positions.size());
        const SurfaceId surface = surfaces.empty() ? SurfaceId::None : surfaces[index / 3];
        triangles.push_back(JPH::IndexedTriangle(indices[index], indices[index + 1], indices[index + 2], 0,
                                                 static_cast<u32>(surface)));
    }
    // The constructor takes away the triangles that are there twice, and those without an area.
    JPH::MeshShapeSettings settings(std::move(vertices), std::move(triangles));
    settings.mPerTriangleUserData = !surfaces.empty(); // it costs a quarter of the memory
    JPH::RefConst<JPH::Shape> shape = checked(settings.Create(), "Cannot make a collision mesh");
    if (shape == nullptr)
    {
        return std::nullopt;
    }
    return CollisionShape(std::make_shared<const Impl>(Impl{std::move(shape)}));
}

std::optional<CollisionShape> CollisionShape::scaled(const math::Vec3& factors) const
{
    KAY_ASSERT(isValid());
    // Jolt would make a sphere under a non-uniform scale one of another size without saying so, and would
    // only assert on a single factor of 0.
    if (factors.x == 0.0f || factors.y == 0.0f || factors.z == 0.0f ||
        !m_impl->shape->IsValidScale(toJolt(factors)))
    {
        logError("Cannot scale a collision shape by ({}, {}, {})", factors.x, factors.y, factors.z);
        return std::nullopt;
    }
    JPH::RefConst<JPH::Shape> shape =
        checked(m_impl->shape->ScaleShape(toJolt(factors)), "Cannot scale a collision shape");
    if (shape == nullptr)
    {
        return std::nullopt;
    }
    return CollisionShape(std::make_shared<const Impl>(Impl{std::move(shape)}));
}

bool CollisionShape::canMove() const
{
    return isValid() && !m_impl->shape->MustBeStatic();
}

math::Aabb CollisionShape::bounds() const
{
    if (!isValid())
    {
        return {};
    }
    // Jolt's are around the center of mass.
    const JPH::AABox box = m_impl->shape->GetLocalBounds();
    const JPH::Vec3 center = m_impl->shape->GetCenterOfMass();
    return {fromJolt(box.mMin + center), fromJolt(box.mMax + center)};
}

u32 CollisionShape::triangleCount() const
{
    if (!isValid())
    {
        return 0;
    }
    JPH::Shape::VisitedShapes visited;
    return m_impl->shape->GetStatsRecursive(visited).mNumTriangles;
}

u64 CollisionShape::memoryBytes() const
{
    if (!isValid())
    {
        return 0;
    }
    JPH::Shape::VisitedShapes visited;
    return m_impl->shape->GetStatsRecursive(visited).mSizeBytes;
}

f32 CollisionShape::volume() const
{
    return canMove() ? m_impl->shape->GetVolume() : 0.0f;
}

void CollisionShape::save(std::vector<std::byte>& bytes) const
{
    KAY_ASSERT(isValid());
    ByteWriter writer(bytes);
    JPH::Shape::ShapeToIDMap shapes;
    JPH::Shape::MaterialToIDMap materials;
    m_impl->shape->SaveWithChildren(writer, shapes, materials);
}

std::optional<CollisionShape> CollisionShape::load(std::span<const std::byte> bytes)
{
    KAY_PROFILE_ZONE("Load a collision shape");
    assertLibrary();
    ByteReader reader(bytes);
    JPH::Shape::IDToShapeMap shapes;
    JPH::Shape::IDToMaterialMap materials;
    JPH::RefConst<JPH::Shape> shape =
        checked(JPH::Shape::sRestoreWithChildren(reader, shapes, materials), "Cannot read a collision shape");
    if (shape == nullptr)
    {
        return std::nullopt;
    }
    return CollisionShape(std::make_shared<const Impl>(Impl{std::move(shape)}));
}

u32 CollisionShape::formatVersion()
{
    return (JPH_VERSION_MAJOR << 16) | (JPH_VERSION_MINOR << 8) | JPH_VERSION_PATCH;
}

} // namespace kay::physics
