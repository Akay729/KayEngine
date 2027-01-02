// SPDX-License-Identifier: MIT
// The pass "LightClusters": the lists that the GPU writes, compared with the lights that reach random points
// of the view, computed on the CPU. That the image does not change with them is in LightingTests.cpp.
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <optional>
#include <random>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/render/FrameConstantsBuffer.h"
#include "kay/render/LightClustersPass.h"
#include "kay/render/LightingPass.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderView.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"

#ifndef KAY_SHADER_DIR
#    error "KAY_SHADER_DIR must name the compiled engine shaders (defined in tests/CMakeLists.txt)"
#endif

namespace
{

using kay::f32;
using kay::u32;
using kay::u64;
using kay::usize;
using kay::assets::LightType;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::math::Vec4;
using kay::render::FrameConstantsBuffer;
using kay::render::LightClusters;
using kay::render::LightClustersPass;
using kay::render::RenderCamera;
using kay::render::RenderLight;

constexpr kay::platform::Extent2D kSize{1280, 720};
constexpr f32 kNearPlane = 0.1f;

// The lists of a frame, read back.
struct Lists
{
    std::vector<u32> words;
    u32 maxLights = 0;
    kay::rhi::BufferHandle buffer; // the pass's

    [[nodiscard]] std::span<const u32> of(u32 cluster) const
    {
        const usize start = usize{cluster} * (maxLights + 2);
        return std::span(words).subspan(start + 1, words[start]);
    }
    [[nodiscard]] u32 total() const
    {
        u32 sum = 0;
        for (u32 cluster = 0; cluster < LightClustersPass::kClusterCount; ++cluster)
        {
            sum += static_cast<u32>(of(cluster).size());
        }
        return sum;
    }
};

struct ClustersFixture
{
    std::optional<kay::rhi::Device> device;
    std::optional<FrameConstantsBuffer> frameConstants;
    std::optional<LightClustersPass> pass;
    RenderCamera camera;

    ClustersFixture()
    {
        kay::rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        device = kay::rhi::Device::create(desc);
        REQUIRE(device.has_value());
        frameConstants = FrameConstantsBuffer::create(*device);
        REQUIRE(frameConstants.has_value());
        const std::optional<std::vector<std::byte>> shader =
            kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "light_clusters.spv");
        REQUIRE(shader.has_value());
        kay::render::LightClustersPassDesc passDesc;
        passDesc.shader = *shader;
        pass = LightClustersPass::create(*device, passDesc);
        REQUIRE(pass.has_value());
        // Turned on every axis, so that a mistake between the spaces shows.
        camera.position = Vec3(3.0f, 1.5f, -2.0f);
        camera.view = kay::math::lookAt(camera.position, camera.position + Vec3(0.6f, -0.2f, 0.8f),
                                        Vec3(0.1f, 1.0f, 0.0f));
        camera.projection =
            kay::math::perspectiveReverseZ(kay::math::radians(60.0f), 16.0f / 9.0f, kNearPlane);
        camera.nearPlane = kNearPlane;
    }

    // One frame of the pass; the lists are read when `read`.
    [[nodiscard]] Lists run(std::span<const RenderLight> lights, u32 maxLights, bool read = true)
    {
        kay::render::TexturePool pool(*device);
        kay::render::RenderGraph graph;
        const u64 constants = frameConstants->write(camera, kSize, 0);
        const std::optional<LightClusters> clusters =
            pass->addPass(graph, constants, camera.view, camera.projection, lights, maxLights);
        REQUIRE(clusters.has_value());
        CHECK(clusters->maxLights == maxLights);
        bool executed = false;
        REQUIRE(device->submitImmediate([&](kay::rhi::CommandList& commands)
                                        { executed = graph.execute(pool, commands); }));
        REQUIRE(executed);
        Lists lists;
        if (read)
        {
            lists.maxLights = maxLights;
            lists.words.resize(usize{LightClustersPass::kClusterCount} * (maxLights + 2));
            lists.buffer = clusters->buffer;
            REQUIRE(device->readBuffer(clusters->buffer, 0, std::as_writable_bytes(std::span(lists.words))));
        }
        return lists;
    }

    void checkNoMessages() const
    {
        CHECK(device->validationMessageCount() == 0u);
        CHECK(device->loaderMessageCount() == 0u);
        CHECK(device->memoryBudgetOverruns() == 0u);
    }
};

// The cluster of a point `distance` meters away along the camera's axis, shown at (u, v) of the image, from 0
// to 1 from the top left corner: the definition of shaders/common/clusters.slang.
[[nodiscard]] u32 clusterOf(f32 u, f32 v, f32 distance)
{
    const u32 column = std::min(static_cast<u32>(u * 16.0f), 15u);
    const u32 row = std::min(static_cast<u32>(v * 9.0f), 8u);
    u32 slice = 0;
    if (distance >= 0.5f)
    {
        const f32 slices = std::log2(distance / 0.5f) / (std::log2(100.0f / 0.5f) / 23.0f);
        slice = std::min(1 + static_cast<u32>(slices), 23u);
    }
    return column + 16 * (row + 9 * slice);
}

[[nodiscard]] bool reaches(const RenderLight& light, const Vec3& point)
{
    const Vec3 offset = point - light.position;
    const f32 distance = glm::length(offset);
    if (distance > kay::render::lightReach(light))
    {
        return false;
    }
    return light.type == LightType::Point || distance < 1e-4f ||
           glm::dot(offset / distance, light.direction) >= std::cos(light.outerConeAngle);
}

} // namespace

TEST_CASE("render::lightReach: the range, or where the light is too weak to count")
{
    RenderLight light;
    light.range = 7.0f;
    light.intensity = 1e6f;
    CHECK(kay::render::lightReach(light) == 7.0f);
    light.range = 0.0f;
    light.intensity = 100.0f;
    light.color = Vec3(0.25f, 1.0f, 0.5f);
    CHECK(kay::render::lightReach(light) == doctest::Approx(100.0f)); // 100 cd at 100 m: 0.01 lux
    light.color = Vec3(0.0f);
    CHECK(kay::render::lightReach(light) == 0.0f);
}

TEST_CASE("render::LightClustersPass: every light that reaches a point is in the list of its cluster")
{
    ClustersFixture fixture;
    std::mt19937 random(20261231); // the same lights and points at every run
    const auto number = [&random](f32 min, f32 max)
    {
        return min + (max - min) * static_cast<f32>(random() % 100001) / 100000.0f;
    };
    const auto direction = [&]
    {
        return glm::normalize(Vec3(number(-1.0f, 1.0f), number(-1.0f, 1.0f), number(-1.0f, 1.0f)) + 1e-3f);
    };
    const Mat4 worldFromView = glm::inverse(fixture.camera.view);
    const f32 tangent = std::tan(kay::math::radians(30.0f));
    // The point shown at (u, v), `distance` meters away along the camera's axis.
    const auto pointAt = [&](f32 u, f32 v, f32 distance)
    {
        const Vec3 view((u * 2.0f - 1.0f) * tangent * 16.0f / 9.0f * distance,
                        (1.0f - v * 2.0f) * tangent * distance, -distance);
        return Vec3(worldFromView * Vec4(view, 1.0f));
    };
    // In and around the view, small and large, near and far.
    std::vector<RenderLight> lights(300);
    for (usize i = 0; i < lights.size(); ++i)
    {
        RenderLight& light = lights[i];
        const f32 distance = std::exp2(number(-3.0f, 7.5f));
        light.position = pointAt(number(-0.2f, 1.2f), number(-0.2f, 1.2f), distance);
        light.range = number(0.1f, 0.5f) * std::max(distance, 1.0f);
        light.direction = direction();
        light.type = i % 3 == 0 ? LightType::Point : i % 3 == 1 ? LightType::Spot : LightType::Directional;
        light.outerConeAngle = number(0.05f, 1.57f);
        light.innerConeAngle = light.outerConeAngle * 0.5f;
    }
    // One that reaches everywhere, and one around the camera.
    lights[0].range = 1000.0f;
    lights[3].position = fixture.camera.position;

    const Lists lists = fixture.run(lights, 256);
    u32 missed = 0;
    u32 reached = 0;
    constexpr u32 kPoints = 20000;
    for (u32 i = 0; i < kPoints; ++i)
    {
        const f32 u = number(0.0f, 1.0f);
        const f32 v = number(0.0f, 1.0f);
        const f32 distance = std::exp2(number(std::log2(kNearPlane), 8.0f));
        const Vec3 point = pointAt(u, v, distance);
        const std::span<const u32> list = lists.of(clusterOf(u, v, distance));
        for (u32 light = 0; light < lights.size(); ++light)
        {
            if (lights[light].type != LightType::Directional && reaches(lights[light], point))
            {
                ++reached;
                missed += std::ranges::binary_search(list, light) ? 0u : 1u;
            }
        }
    }
    CHECK(missed == 0);
    CHECK(reached > kPoints);
    // In order, without the directional ones, and with few more than what is needed.
    u32 wrong = 0;
    for (u32 cluster = 0; cluster < LightClustersPass::kClusterCount; ++cluster)
    {
        const std::span<const u32> list = lists.of(cluster);
        wrong += std::ranges::is_sorted(list, std::ranges::less_equal{}) ? 0u : 1u;
        wrong += std::ranges::any_of(list, [&lights](u32 light)
                                     { return lights[light].type == LightType::Directional; })
                     ? 1u
                     : 0u;
    }
    CHECK(wrong == 0);
    const f32 average = static_cast<f32>(lists.total()) / LightClustersPass::kClusterCount;
    CAPTURE(average);
    CHECK(average < 3.0f * static_cast<f32>(reached) / kPoints);
    fixture.checkNoMessages();
}

TEST_CASE("render::LightClustersPass: a light out of the view is in no list")
{
    ClustersFixture fixture;
    const Mat4 worldFromView = glm::inverse(fixture.camera.view);
    const auto at = [&](f32 x, f32 y, f32 z)
    {
        RenderLight light;
        light.position = Vec3(worldFromView * Vec4(x, y, z, 1.0f));
        light.range = 2.0f;
        return light;
    };
    // Behind, above, on the left; and a sun, which needs no list.
    std::vector<RenderLight> lights = {at(0.0f, 0.0f, 3.0f), at(0.0f, 12.0f, -10.0f),
                                       at(-20.0f, 0.0f, -10.0f), RenderLight{}};
    lights[3].type = LightType::Directional;
    CHECK(fixture.run(lights, 16).total() == 0);
    CHECK(fixture.pass->lightCount() == 0);
    // In the middle, 10 m away: in a few clusters around it, not in those near the camera nor in the corners.
    lights.push_back(at(0.0f, 0.0f, -10.0f));
    const Lists lists = fixture.run(lights, 16);
    CHECK(fixture.pass->lightCount() == 1);
    REQUIRE(lists.of(clusterOf(0.5f, 0.5f, 10.0f)).size() == 1);
    CHECK(lists.of(clusterOf(0.5f, 0.5f, 10.0f))[0] == 4);
    CHECK(lists.of(clusterOf(0.5f, 0.5f, 6.0f)).empty());
    CHECK(lists.of(clusterOf(0.5f, 0.5f, 15.0f)).empty());
    CHECK(lists.of(clusterOf(0.01f, 0.01f, 10.0f)).empty());
    // A spot there that shines away from the camera does not light what is nearer.
    lights[4].type = LightType::Spot;
    lights[4].direction = Vec3(worldFromView * Vec4(0.0f, 0.0f, -1.0f, 0.0f));
    lights[4].outerConeAngle = 0.4f;
    lights[4].range = 8.0f;
    const Lists cone = fixture.run(lights, 16);
    CHECK(cone.of(clusterOf(0.5f, 0.5f, 14.0f)).size() == 1);
    CHECK(cone.of(clusterOf(0.5f, 0.5f, 5.0f)).empty());
    CHECK(cone.of(clusterOf(0.9f, 0.5f, 10.0f)).empty());
    fixture.checkNoMessages();
}

TEST_CASE("render::LightClustersPass: a list ends with a zero, whatever its memory held before")
{
    // llvmpipe reads the number after the last one, and the light it names: it must be one that exists.
    ClustersFixture fixture;
    std::vector<RenderLight> lights(3);
    for (RenderLight& light : lights)
    {
        light.position = fixture.camera.position + Vec3(0.6f, -0.2f, 0.8f) * 3.0f;
        light.range = 2.0f;
        light.intensity = 100.0f;
    }
    Lists lists = fixture.run(lights, 3);
    std::ranges::fill(lists.words, 0xFF000000u);
    REQUIRE(fixture.device->uploadBuffer(lists.buffer, 0, std::as_bytes(std::span(lists.words))));
    lists = fixture.run(lights, 3);
    u32 full = 0;
    u32 withoutEnd = 0;
    for (u32 cluster = 0; cluster < LightClustersPass::kClusterCount; ++cluster)
    {
        const std::span<const u32> list = lists.of(cluster);
        full += list.size() == 3 ? 1u : 0u;
        withoutEnd += list.data()[list.size()] != 0 ? 1u : 0u; // the span leaves it out
    }
    CHECK(full > 0);
    CHECK(full < LightClustersPass::kClusterCount);
    CHECK(withoutEnd == 0);
    fixture.checkNoMessages();
}

TEST_CASE("render::LightClustersPass: a full cluster keeps the first lights, and is counted")
{
    ClustersFixture fixture;
    const Mat4 worldFromView = glm::inverse(fixture.camera.view);
    std::vector<RenderLight> lights(20);
    for (RenderLight& light : lights)
    {
        light.position = Vec3(worldFromView * Vec4(0.0f, 0.0f, -10.0f, 1.0f));
        light.range = 2.0f;
    }
    CHECK_FALSE(fixture.pass->statistics().has_value());
    const Lists lists = fixture.run(lights, 4);
    const std::span<const u32> list = lists.of(clusterOf(0.5f, 0.5f, 10.0f));
    CHECK(std::vector<u32>(list.begin(), list.end()) == std::vector<u32>{0, 1, 2, 3});
    // What the GPU counts comes back some frames later, with a warning.
    const kay::tests::ExpectedErrors expectedErrors;
    for (u32 frame = 0; frame < kay::rhi::kFramesInFlight; ++frame)
    {
        static_cast<void>(fixture.run(lights, 4, false));
    }
    std::optional<kay::render::LightClusterStatistics> statistics = fixture.pass->statistics();
    REQUIRE(statistics.has_value());
    CHECK(statistics->most == 20);
    CHECK(statistics->overflowed == lists.total() / 4);
    CHECK(statistics->averageLights ==
          doctest::Approx(static_cast<f32>(lists.total()) / LightClustersPass::kClusterCount));
    // With longer lists they all fit, and the counts start again from zero.
    for (u32 frame = 0; frame <= kay::rhi::kFramesInFlight; ++frame)
    {
        static_cast<void>(fixture.run(lights, 32, false));
    }
    statistics = fixture.pass->statistics();
    REQUIRE(statistics.has_value());
    CHECK(statistics->most == 20);
    CHECK(statistics->overflowed == 0);
    fixture.checkNoMessages();
}
