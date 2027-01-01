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
using kay::render::DetailView;
using kay::render::FrameGeometry;
using kay::render::FramePart;
using kay::render::GpuAssets;
using kay::render::PartGroup;
using kay::render::PartVariant;
using kay::render::RenderInstance;
using kay::render::RenderView;
using kay::render::VisibleParts;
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

    VisibleParts visible;
    visible.parts.resize(9); // replaced, not added to
    fixture.geometry->partsInside(*fixture.assets, std::nullopt, std::nullopt, visible);
    REQUIRE(visible.parts.size() == 4);
    for (u32 i = 0; i < 4; ++i)
    {
        CHECK(visible.parts[i].part == i);
        CHECK(visible.parts[i].indexCount == 3);
    }
    CHECK(visible.culledCount == 0);
    CHECK(visible.triangleCount == 4);

    // Five meters in front of the triangle at 10, which fills a part of the image: the ones at 0 and 20 are
    // outside. The part without a box, out of view too, stays in: nothing says where it is.
    const Mat4 projection = kay::math::perspectiveReverseZ(kay::math::radians(60.0f), 1.0f, 0.1f);
    const Mat4 camera =
        kay::math::lookAt(Vec3(10.5f, 0.5f, 5.0f), Vec3(10.5f, 0.5f, 0.0f), Vec3(0.0f, 1.0f, 0.0f));
    fixture.geometry->partsInside(*fixture.assets, Frustum::fromViewProjection(projection * camera),
                                  std::nullopt, visible);
    REQUIRE(visible.parts.size() == 2);
    CHECK(visible.culledCount == 2);
    CHECK(visible.triangleCount == 2);
    checkPart(fixture.geometry->parts()[visible.parts[0].part], variant(CullMode::Back, false), 1, 0);
    checkPart(fixture.geometry->parts()[visible.parts[1].part], variant(CullMode::Back, true), 0, 1);
    // The indices are those of the part: the second of its mesh starts after the three of the first.
    CHECK(visible.parts[0].firstIndex == 0);
    CHECK(visible.parts[1].firstIndex == 3);

    // Seen from behind all of them, looking away, only that one is left.
    const Mat4 away =
        kay::math::lookAt(Vec3(10.5f, 0.5f, 5.0f), Vec3(10.5f, 0.5f, 10.0f), Vec3(0.0f, 1.0f, 0.0f));
    fixture.geometry->partsInside(*fixture.assets, Frustum::fromViewProjection(projection * away),
                                  std::nullopt, visible);
    CHECK(visible.parts.size() == 1);
    CHECK(visible.culledCount == 3);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::FrameGeometry: only the light that casts the shadow sees the instances that are for it")
{
    GeometryFixture fixture;
    RenderView view;
    view.instances.push_back(RenderInstance{1, Mat4(1.0f)});
    view.instances.push_back(RenderInstance{0, Mat4(1.0f)});
    view.instances[1].shadowOnly = true;
    REQUIRE(fixture.geometry->update(view, *fixture.assets));
    REQUIRE(fixture.geometry->parts().size() == 4);

    VisibleParts visible;
    fixture.geometry->partsInside(*fixture.assets, std::nullopt, std::nullopt, visible);
    REQUIRE(visible.parts.size() == 1);
    CHECK(fixture.geometry->parts()[visible.parts[0].part].instance == 0);
    CHECK(visible.culledCount == 3);
    CHECK(visible.triangleCount == 1);
    fixture.geometry->partsInside(*fixture.assets, std::nullopt, std::nullopt, visible, PartGroup::Shadow);
    CHECK(visible.parts.size() == 4);
    CHECK(visible.culledCount == 0);
    // The frustum of the light leaves them out as the others.
    const Mat4 projection = kay::math::perspectiveReverseZ(kay::math::radians(60.0f), 1.0f, 0.1f);
    const Mat4 away =
        kay::math::lookAt(Vec3(0.5f, 0.5f, 5.0f), Vec3(0.5f, 0.5f, 10.0f), Vec3(0.0f, 1.0f, 0.0f));
    fixture.geometry->partsInside(*fixture.assets, Frustum::fromViewProjection(projection * away),
                                  std::nullopt, visible, PartGroup::Shadow);
    CHECK(visible.parts.empty());
    CHECK(visible.culledCount == 4);

    // And what casts no shadow is for the camera alone.
    view.instances[1].shadowOnly = false;
    view.instances[1].castsShadow = false;
    REQUIRE(fixture.geometry->update(view, *fixture.assets));
    fixture.geometry->partsInside(*fixture.assets, std::nullopt, std::nullopt, visible);
    CHECK(visible.parts.size() == 4);
    fixture.geometry->partsInside(*fixture.assets, std::nullopt, std::nullopt, visible, PartGroup::Shadow);
    REQUIRE(visible.parts.size() == 1);
    CHECK(fixture.geometry->parts()[visible.parts[0].part].instance == 0);
    CHECK(visible.culledCount == 3);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::FrameGeometry: the transparent parts come last, and only who asks for them gets them")
{
    // Of the three parts of the first mesh, the one with the mask is transparent instead.
    SceneAsset asset = testAsset();
    asset.materials[1].alphaMode = AlphaMode::Blend;
    GeometryFixture fixture(asset);
    RenderView view;
    view.camera.position = Vec3(10.5f, 0.5f, 7.0f);
    view.instances.push_back(RenderInstance{0, Mat4(1.0f)});
    view.instances.push_back(RenderInstance{1, Mat4(1.0f)});
    view.instances.push_back(RenderInstance{0, glm::scale(Mat4(1.0f), Vec3(-1.0f, 1.0f, 1.0f))});
    REQUIRE(fixture.geometry->update(view, *fixture.assets));
    const std::span<const FramePart> parts = fixture.geometry->parts();
    REQUIRE(parts.size() == 7);
    for (usize i = 0; i < parts.size(); ++i)
    {
        CAPTURE(i);
        CHECK(parts[i].transparent == (i >= 5));
    }
    // In the order of the view, with the variant that the shadow map draws. Their distance is that of the
    // middle of their mesh, which goes from 0 to 21 m: seven meters from the camera, and 21 more to the side
    // when mirrored.
    checkPart(parts[5], variant(CullMode::Back, true), 0, 1);
    checkPart(parts[6], variant(CullMode::Front, true), 2, 1);
    CHECK(parts[5].cameraDistance == doctest::Approx(7.0f));
    CHECK(parts[6].cameraDistance == doctest::Approx(std::sqrt(7.0f * 7.0f + 21.0f * 21.0f)));

    VisibleParts visible;
    fixture.geometry->partsInside(*fixture.assets, std::nullopt, std::nullopt, visible);
    REQUIRE(visible.parts.size() == 5);
    CHECK(visible.parts[4].part == 4);
    fixture.geometry->partsInside(*fixture.assets, std::nullopt, std::nullopt, visible,
                                  PartGroup::Transparent);
    REQUIRE(visible.parts.size() == 2);
    CHECK(visible.parts[0].part == 5);
    CHECK(visible.parts[1].part == 6);
    CHECK(visible.culledCount == 0);
    fixture.geometry->partsInside(*fixture.assets, std::nullopt, std::nullopt, visible, PartGroup::Shadow);
    CHECK(visible.parts.size() == 7);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::FrameGeometry: each part has the simplest level of detail whose error is not seen")
{
    // A triangle, from (0, 0, 0) to (1, 1, 0), that claims to have 30 indices, and two simpler versions of
    // itself: one centimeter off, and ten.
    SceneAsset asset;
    SceneMesh& mesh = asset.meshes.emplace_back();
    addTriangle(mesh, 0.0f, kay::assets::kNoIndex);
    for (u32 i = 0; i < 48; ++i)
    {
        mesh.indices.push_back(mesh.indices[i % 3]);
    }
    kay::assets::MeshPart& part = mesh.parts.front();
    part.indexCount = 30;
    part.lodCount = 2;
    part.lods[0] = {30, 12, 0.01f};
    part.lods[1] = {42, 6, 0.1f};
    kay::assets::computeBounds(mesh);
    GeometryFixture fixture(asset);

    // The indices drawn for the mesh placed by `world`, seen from `position` with `maxError` pixels, where a
    // meter one meter away takes 100 pixels.
    const auto drawn = [&fixture](const Mat4& world, const Vec3& position, f32 maxError)
    {
        RenderView view;
        view.instances.push_back(RenderInstance{0, world});
        REQUIRE(fixture.geometry->update(view, *fixture.assets));
        VisibleParts visible;
        fixture.geometry->partsInside(*fixture.assets, std::nullopt, DetailView{position, 100.0f, maxError},
                                      visible);
        REQUIRE(visible.parts.size() == 1);
        CHECK(visible.triangleCount == visible.parts[0].indexCount / 3);
        CHECK(visible.parts[0].firstIndex == (visible.parts[0].indexCount == 30   ? 0u
                                              : visible.parts[0].indexCount == 12 ? 30u
                                                                                  : 42u));
        return visible.parts[0].indexCount;
    };
    const Mat4 still(1.0f);
    // A centimeter is a pixel at 1 m, and 10 centimeters at 10 m: from the nearest point of the box.
    CHECK(drawn(still, Vec3(0.5f, 0.5f, 0.0f), 1.0f) == 30);
    CHECK(drawn(still, Vec3(0.5f, 0.5f, 0.99f), 1.0f) == 30);
    CHECK(drawn(still, Vec3(0.5f, 0.5f, 1.01f), 1.0f) == 12);
    CHECK(drawn(still, Vec3(0.5f, 0.5f, -9.99f), 1.0f) == 12);
    CHECK(drawn(still, Vec3(11.01f, 0.5f, 0.0f), 1.0f) == 6);
    CHECK(drawn(still, Vec3(10.9f, 0.5f, 0.0f), 1.0f) == 12);
    // Twice the error allowed, half the distance; a mesh three times as large, three times the error.
    CHECK(drawn(still, Vec3(0.5f, 0.5f, 0.51f), 2.0f) == 12);
    CHECK(drawn(still, Vec3(0.5f, 0.5f, 5.01f), 2.0f) == 6);
    const Mat4 stretched = glm::scale(still, Vec3(1.0f, 3.0f, 1.0f));
    CHECK(drawn(stretched, Vec3(0.5f, 0.5f, 2.99f), 1.0f) == 30);
    CHECK(drawn(stretched, Vec3(0.5f, 0.5f, 3.01f), 1.0f) == 12);
    CHECK(fixture.geometry->parts()[0].scale == doctest::Approx(3.0f));

    // A camera: at 90 degrees half the image is as high as the distance.
    const DetailView camera =
        DetailView::of(Vec3(1.0f, 2.0f, 3.0f),
                       kay::math::perspectiveReverseZ(kay::math::radians(90.0f), 1.5f, 0.1f), 1080, 0.5f);
    CHECK(camera.pixelsPerMeter == doctest::Approx(540.0f));
    CHECK(camera.position == Vec3(1.0f, 2.0f, 3.0f));
    CHECK(camera.maxError == 0.5f);
    checkNoMessages(*fixture.device);
}

TEST_CASE("render::FrameGeometry: the back faces of an opaque solid are left out, though it is double-sided")
{
    SceneAsset asset;
    asset.materials.resize(2);
    asset.materials[0].doubleSided = true;
    asset.materials[1].doubleSided = true;
    asset.materials[1].alphaMode = AlphaMode::Mask;
    SceneMesh& mesh = asset.meshes.emplace_back();
    for (const u32 material : {0u, 0u, 1u})
    {
        addTriangle(mesh, 0.0f, material);
    }
    kay::assets::computeBounds(mesh);
    mesh.parts[1].closed = true; // so says the asset
    mesh.parts[2].closed = true;
    GeometryFixture fixture(asset);
    RenderView view;
    view.instances.push_back(RenderInstance{0, Mat4(1.0f)});
    view.instances.push_back(RenderInstance{0, glm::scale(Mat4(1.0f), Vec3(-1.0f, 1.0f, 1.0f))});
    REQUIRE(fixture.geometry->update(view, *fixture.assets));
    const std::span<const FramePart> parts = fixture.geometry->parts();
    REQUIRE(parts.size() == 6);
    checkPart(parts[0], variant(CullMode::Back, false), 0, 1);
    checkPart(parts[1], variant(CullMode::Front, false), 1, 1);
    checkPart(parts[2], variant(CullMode::None, false), 0, 0);
    checkPart(parts[3], variant(CullMode::None, false), 1, 0);
    // Through the holes of a mask one sees the inside.
    checkPart(parts[4], variant(CullMode::None, true), 0, 2);
    checkPart(parts[5], variant(CullMode::None, true), 1, 2);
    checkNoMessages(*fixture.device);
}
