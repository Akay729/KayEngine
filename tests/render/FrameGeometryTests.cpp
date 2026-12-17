// SPDX-License-Identifier: MIT
// What a frame draws (render::FrameGeometry): the parts that a RenderView turns into, the pipeline each one
// needs, its box in the world and what a frustum leaves of them. The data of the instances are read on the
// GPU, and tested with the pass that draws them (GBufferTests.cpp).
#include <array>
#include <optional>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/render/FrameGeometry.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/RenderView.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"

namespace
{

using kay::f32;
using kay::u32;
using kay::usize;
using kay::assets::AlphaMode;
using kay::assets::SceneAsset;
using kay::assets::SceneMesh;
using kay::math::Aabb;
using kay::math::Frustum;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::render::FrameGeometry;
using kay::render::FramePart;
using kay::render::GpuAssets;
using kay::render::PartVariant;
using kay::render::RenderInstance;
using kay::render::RenderView;
using kay::rhi::CullMode;
using kay::rhi::Device;

[[nodiscard]] std::optional<Device> createTestDevice()
{
    kay::rhi::DeviceDesc desc;
    desc.applicationName = "kay-tests";
    return Device::create(desc);
}

// Adds to `mesh` a part with one triangle, whose box goes from (x, 0, 0) to (x + 1, 1, 0).
void addTriangle(SceneMesh& mesh, f32 x, u32 material)
{
    kay::assets::MeshPart part;
    part.firstIndex = static_cast<u32>(mesh.indices.size());
    part.indexCount = 3;
    part.material = material;
    mesh.parts.push_back(part);
    for (const std::array<f32, 2>& corner :
         {std::array<f32, 2>{0.0f, 0.0f}, std::array<f32, 2>{1.0f, 0.0f}, std::array<f32, 2>{0.0f, 1.0f}})
    {
        mesh.indices.push_back(static_cast<u32>(mesh.vertices.size()));
        kay::assets::MeshVertex vertex{};
        vertex.position = {x + corner[0], corner[1], 0.0f};
        vertex.normal = {0.0f, 0.0f, 1.0f};
        mesh.vertices.push_back(vertex);
    }
}

// Materials 0 to 2: opaque, with an alpha mask, and double-sided. Mesh 0 has a part with each of them, at
// x = 0, 10 and 20; mesh 1 an opaque one at 0.
[[nodiscard]] SceneAsset testAsset()
{
    SceneAsset asset;
    asset.materials.resize(3);
    asset.materials[1].alphaMode = AlphaMode::Mask;
    asset.materials[2].doubleSided = true;
    SceneMesh& row = asset.meshes.emplace_back();
    row.name = "test: row";
    for (u32 material = 0; material < 3; ++material)
    {
        addTriangle(row, 10.0f * static_cast<f32>(material), material);
    }
    SceneMesh& single = asset.meshes.emplace_back();
    single.name = "test: single";
    addTriangle(single, 0.0f, 0);
    for (SceneMesh& mesh : asset.meshes)
    {
        kay::assets::computeBounds(mesh);
    }
    return asset;
}

// The device, the meshes of testAsset on it, numbered from 0, and the geometry, destroyed in the reverse
// order.
struct GeometryFixture
{
    std::optional<Device> device;
    std::optional<GpuAssets> assets;
    std::optional<FrameGeometry> geometry;

    explicit GeometryFixture(const SceneAsset& asset = testAsset())
    {
        device = createTestDevice();
        REQUIRE(device.has_value());
        assets.emplace(*device);
        REQUIRE(assets->addAsset(asset) == 0u);
        device->flushUploads();
        geometry.emplace(*device);
    }
};

[[nodiscard]] u32 variant(CullMode cullMode, bool masked)
{
    return PartVariant{cullMode, masked}.index();
}

void checkPart(const FramePart& part, u32 variantIndex, u32 instance, u32 index)
{
    CHECK(part.variant == variantIndex);
    CHECK(part.instance == instance);
    CHECK(part.part == index);
}

void checkBounds(const Aabb& actual, const Vec3& min, const Vec3& max)
{
    CHECK(actual.min == min);
    CHECK(actual.max == max);
}

void checkNoMessages(const Device& device)
{
    CHECK(device.validationMessageCount() == 0u);
    CHECK(device.loaderMessageCount() == 0u);
    CHECK(device.memoryBudgetOverruns() == 0u);
}

} // namespace

TEST_CASE("render::PartVariant: every number is one variant")
{
    for (u32 index = 0; index < kay::render::kPartVariantCount; ++index)
    {
        CAPTURE(index);
        CHECK(PartVariant::fromIndex(index).index() == index);
    }
    CHECK(PartVariant{}.index() == 0);
    CHECK((PartVariant::fromIndex(variant(CullMode::None, true)).cullMode == CullMode::None));
    CHECK(PartVariant::fromIndex(variant(CullMode::None, true)).masked);
    CHECK((PartVariant::fromIndex(variant(CullMode::Front, false)).cullMode == CullMode::Front));
    CHECK_FALSE(PartVariant::fromIndex(variant(CullMode::Front, false)).masked);
}

TEST_CASE("render::FrameGeometry: the parts of the instances, grouped by the pipeline that draws them")
{
    GeometryFixture fixture;
    RenderView view;
    REQUIRE(fixture.geometry->update(view, *fixture.assets));
    CHECK(fixture.geometry->parts().empty());
    CHECK(fixture.geometry->instanceData() == 0);

    view.instances.push_back(RenderInstance{0, glm::translate(Mat4(1.0f), Vec3(0.0f, 5.0f, 0.0f))});
    view.instances.push_back(RenderInstance{1, Mat4(1.0f)});
    view.instances.push_back(RenderInstance{7, Mat4(1.0f)}); // not on the GPU
    view.instances.push_back(RenderInstance{0, glm::scale(Mat4(1.0f), Vec3(-2.0f, 1.0f, 1.0f))}); // mirrored
    {
        const kay::tests::ScopedLogLevel quiet(kay::LogLevel::Info); // the unknown mesh goes to the debug log
        REQUIRE(fixture.geometry->update(view, *fixture.assets));
    }
    CHECK(fixture.geometry->skippedInstances() == 1);
    CHECK(fixture.geometry->instanceData() != 0);
    const std::span<const FramePart> parts = fixture.geometry->parts();
    REQUIRE(parts.size() == 7);
    // Opaque, masked, then those of the mirrored instance, whose front faces are clockwise, and the
    // double-sided ones, which do not care. Within a pipeline, in the order of the view.
    checkPart(parts[0], variant(CullMode::Back, false), 0, 0);
    checkPart(parts[1], variant(CullMode::Back, false), 1, 0);
    checkPart(parts[2], variant(CullMode::Back, true), 0, 1);
    checkPart(parts[3], variant(CullMode::Front, false), 3, 0);
    checkPart(parts[4], variant(CullMode::Front, true), 3, 1);
    checkPart(parts[5], variant(CullMode::None, false), 0, 2);
    checkPart(parts[6], variant(CullMode::None, false), 3, 2);
    CHECK(parts[1].mesh == 1);
    CHECK(parts[6].mesh == 0);
    CHECK_FALSE(parts[5].mirrored);
    CHECK(parts[6].mirrored);
    // Their boxes, carried into the world by the instances.
    checkBounds(parts[0].bounds, Vec3(0.0f, 5.0f, 0.0f), Vec3(1.0f, 6.0f, 0.0f));
    checkBounds(parts[2].bounds, Vec3(10.0f, 5.0f, 0.0f), Vec3(11.0f, 6.0f, 0.0f));
    checkBounds(parts[4].bounds, Vec3(-22.0f, 0.0f, 0.0f), Vec3(-20.0f, 1.0f, 0.0f));

    // None of them moved: none had a transform in the frame before.
    for (const FramePart& part : parts)
    {
        CHECK_FALSE(part.moving);
    }

    // The next frame starts over. The first instance moved since the frame before, the second stayed where it
    // was.
    view.instances.resize(2);
    view.instances[0].previousWorld = Mat4(1.0f);
    view.instances[1].previousWorld = view.instances[1].world;
    REQUIRE(fixture.geometry->update(view, *fixture.assets));
    const std::span<const FramePart> next = fixture.geometry->parts();
    REQUIRE(next.size() == 4);
    CHECK(fixture.geometry->skippedInstances() == 0);
    for (const FramePart& part : next)
    {
        CAPTURE(part.instance);
        CHECK(part.moving == (part.instance == 0));
    }
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::FrameGeometry: partsInside leaves out what the frustum does not see")
{
    SceneAsset asset = testAsset();
    // The single triangle without its box: as a mesh whose maker has not called computeBounds.
    asset.meshes[1].parts[0].bounds = Aabb{};
    GeometryFixture fixture(asset);
    RenderView view;
    view.instances.push_back(RenderInstance{0, Mat4(1.0f)});
    view.instances.push_back(RenderInstance{1, glm::translate(Mat4(1.0f), Vec3(1000.0f, 0.0f, 0.0f))});
    REQUIRE(fixture.geometry->update(view, *fixture.assets));
    REQUIRE(fixture.geometry->parts().size() == 4);

    std::vector<u32> visible = {99}; // replaced, not added to
    fixture.geometry->partsInside(std::nullopt, visible);
    CHECK((visible == std::vector<u32>{0, 1, 2, 3}));

    // Five meters in front of the triangle at 10, which fills a part of the image: the ones at 0 and 20 are
    // outside. The part without a box, out of view too, stays in: nothing says where it is.
    const Mat4 projection = kay::math::perspectiveReverseZ(kay::math::radians(60.0f), 1.0f, 0.1f);
    const Mat4 camera =
        kay::math::lookAt(Vec3(10.5f, 0.5f, 5.0f), Vec3(10.5f, 0.5f, 0.0f), Vec3(0.0f, 1.0f, 0.0f));
    fixture.geometry->partsInside(Frustum::fromViewProjection(projection * camera), visible);
    REQUIRE(visible.size() == 2);
    checkPart(fixture.geometry->parts()[visible[0]], variant(CullMode::Back, false), 1, 0);
    checkPart(fixture.geometry->parts()[visible[1]], variant(CullMode::Back, true), 0, 1);

    // Seen from behind all of them, looking away, only that one is left.
    const Mat4 away =
        kay::math::lookAt(Vec3(10.5f, 0.5f, 5.0f), Vec3(10.5f, 0.5f, 10.0f), Vec3(0.0f, 1.0f, 0.0f));
    fixture.geometry->partsInside(Frustum::fromViewProjection(projection * away), visible);
    CHECK(visible.size() == 1);
    checkNoMessages(*fixture.device);
}
