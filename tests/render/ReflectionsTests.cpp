// SPDX-License-Identifier: MIT
// The reflection probes in the frame: render::GpuReflections, which brings their cubemaps to the GPU, and
// shaders/common/reflections.slang, which finds in them what a surface reflects.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "kay/assets/Image.h"
#include "kay/assets/ReflectionProbes.h"
#include "kay/bake/Bc6hEncoder.h"
#include "kay/core/File.h"
#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Cubemap.h"
#include "kay/math/Math.h"
#include "kay/render/GpuReflections.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"

using kay::f32;
using kay::u32;
using kay::u64;
using kay::usize;
using kay::assets::Image;
using kay::assets::ReflectionProbe;
using kay::assets::ReflectionProbes;
using kay::math::Vec3;
using kay::render::GpuReflections;
using kay::tests::ExpectedErrors;

namespace
{

constexpr u32 kSide = 128; // the smallest

// Mirror of ReflectionProbe in shaders/common/reflections.slang.
struct GpuReflectionProbe
{
    std::array<Vec3, 3> axes{};
    Vec3 center{0.0f};
    Vec3 halfSize{0.0f};
    Vec3 position{0.0f};
    f32 fade = 0.0f;
    f32 inverseLuminance = 0.0f;
    f32 lastLevel = 0.0f;
    u32 texture = 0;
};
static_assert(sizeof(GpuReflectionProbe) == 88);

// Mirror of ReflectionCase in reflections_test.slang.
struct ReflectionCase
{
    Vec3 position{0.0f};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    Vec3 toCamera{0.0f, 1.0f, 0.0f};
    Vec3 ambient{1.0f};
    f32 roughness = 0.0f;
};
static_assert(sizeof(ReflectionCase) == 52);

struct ReflectionTestConstants
{
    u64 probes = 0;
    u64 cases = 0;
    u64 results = 0;
    u32 probeCount = 0;
    u32 caseCount = 0;
};

// The color that a probe sees toward a direction.
using Picture = std::function<Vec3(const Vec3& direction)>;

// A camera that sees everything in front of it, from far behind: all the probes of these tests.
[[nodiscard]] kay::math::Frustum everything()
{
    return kay::math::Frustum::fromViewProjection(
        kay::math::perspectiveReverseZ(1.5f, 1.0f, 0.1f) *
        glm::lookAt(Vec3(0.0f, 0.0f, 100.0f), Vec3(0.0f), Vec3(0.0f, 1.0f, 0.0f)));
}

struct ReflectionFixture
{
    std::optional<kay::rhi::Device> device;
    std::optional<kay::bake::Bc6hEncoder> encoder;
    std::optional<GpuReflections> reflections;
    kay::rhi::PipelineHandle pipeline;
    ReflectionProbes probes;
    std::vector<std::shared_ptr<const Image>> images;

    ReflectionFixture()
    {
        kay::rhi::DeviceDesc desc;
        desc.applicationName = "kay-tests";
        device = kay::rhi::Device::create(desc);
        REQUIRE(device.has_value());
        const auto encoderShader =
            kay::readBinaryFile(std::filesystem::path(KAY_SHADER_DIR) / "bc6h_encoder.spv");
        REQUIRE(encoderShader.has_value());
        encoder = kay::bake::Bc6hEncoder::create(*device, *encoderShader);
        REQUIRE(encoder.has_value());
        const auto shader =
            kay::readBinaryFile(std::filesystem::path(KAY_TEST_SHADER_DIR) / "reflections_test.spv");
        REQUIRE(shader.has_value());
        kay::rhi::ComputePipelineDesc pipelineDesc;
        pipelineDesc.shader = *shader;
        pipelineDesc.debugName = "test: reflections";
        pipeline = device->createComputePipeline(pipelineDesc);
        REQUIRE(pipeline.isValid());
        reflections.emplace(*device);
    }

    // The same picture at each level, as if every surface were a mirror.
    [[nodiscard]] std::shared_ptr<const Image> imageOf(const Picture& picture)
    {
        auto image = std::make_shared<Image>();
        image->width = kSide;
        image->height = kSide * kay::math::kCubeFaceCount;
        image->format = kay::assets::PixelFormat::Bc6h;
        image->colorSpace = kay::assets::ColorSpace::Linear;
        image->levels = kay::assets::imageLevels(image->format, image->width, image->height,
                                                 kay::assets::reflectionLevelCount(kSide));
        for (const kay::assets::ImageLevel& level : image->levels)
        {
            const u32 side = level.width;
            std::vector<Vec3> pixels;
            for (u32 y = 0; y < level.height; ++y)
            {
                for (u32 x = 0; x < side; ++x)
                {
                    const f32 texel = 1.0f / static_cast<f32>(side);
                    pixels.push_back(
                        picture(kay::math::cubeDirection(y / side, (static_cast<f32>(x) + 0.5f) * texel,
                                                         (static_cast<f32>(y % side) + 0.5f) * texel)));
                }
            }
            const auto blocks = encoder->encode(pixels, side, level.height);
            REQUIRE(blocks.has_value());
            image->pixels.insert(image->pixels.end(), blocks->blocks.begin(), blocks->blocks.end());
        }
        return image;
    }

    // A probe in the middle of a box that is not turned.
    ReflectionProbe& add(const Vec3& center, const Vec3& halfSize, const Picture& picture,
                         f32 luminance = 1.0f)
    {
        images.push_back(imageOf(picture));
        ReflectionProbe& probe = probes.probes.emplace_back();
        probe.position = center;
        probe.center = center;
        probe.halfSize = halfSize;
        probe.fade = 0.5f;
        probe.luminance = luminance;
        probe.side = kSide;
        probe.image = kay::createGuid();
        return probe;
    }

    void load()
    {
        const u32 loading = reflections->begin(probes);
        for (u32 i = 0; i < images.size(); ++i)
        {
            CHECK(reflections->isLoading());
            reflections->setImage(loading, i, images[i]);
        }
        reflections->waitForUploads();
        CHECK_FALSE(reflections->isLoading());
        REQUIRE_FALSE(reflections->isEmpty());
    }

    [[nodiscard]] std::vector<Vec3> run(const std::vector<ReflectionCase>& cases)
    {
        std::vector<GpuReflectionProbe> table(GpuReflections::kMaxVisible);
        const u32 count = reflections->writeVisible(everything(), Vec3(0.0f, 0.0f, 100.0f),
                                                    std::as_writable_bytes(std::span(table)));
        const auto bufferOf = [this](u64 size)
        {
            kay::rhi::BufferDesc desc;
            desc.size = size;
            desc.debugName = "test: reflections";
            const kay::rhi::BufferHandle buffer = device->createBuffer(desc);
            REQUIRE(buffer.isValid());
            return buffer;
        };
        std::vector<Vec3> results(cases.size());
        const auto probeBuffer = bufferOf(std::span(table).size_bytes());
        const auto caseBuffer = bufferOf(std::span(cases).size_bytes());
        const auto resultBuffer = bufferOf(std::span(results).size_bytes());
        REQUIRE(device->uploadBuffer(probeBuffer, 0, std::as_bytes(std::span(table))));
        REQUIRE(device->uploadBuffer(caseBuffer, 0, std::as_bytes(std::span(cases))));
        ReflectionTestConstants constants;
        constants.probes = device->bufferAddress(probeBuffer);
        constants.cases = device->bufferAddress(caseBuffer);
        constants.results = device->bufferAddress(resultBuffer);
        constants.probeCount = count;
        constants.caseCount = static_cast<u32>(cases.size());
        REQUIRE(device->submitImmediate(
            [&](kay::rhi::CommandList& commands)
            {
                commands.bindPipeline(pipeline);
                commands.pushConstants(constants);
                commands.dispatch((constants.caseCount + 63) / 64);
            }));
        REQUIRE(device->readBuffer(resultBuffer, 0, std::as_writable_bytes(std::span(results))));
        for (const auto buffer : {probeBuffer, caseBuffer, resultBuffer})
        {
            device->destroyBuffer(buffer);
        }
        return results;
    }
};

[[nodiscard]] Picture even(const Vec3& color)
{
    return [color](const Vec3&)
    {
        return color;
    };
}

// Where a ray from inside a box of `halfSize` around the origin meets its sides.
[[nodiscard]] Vec3 sideMet(const Vec3& halfSize, const Vec3& from, const Vec3& direction)
{
    f32 distance = std::numeric_limits<f32>::infinity();
    for (int axis = 0; axis < 3; ++axis)
    {
        if (std::abs(direction[axis]) > 1e-6f)
        {
            const f32 side = direction[axis] > 0.0f ? halfSize[axis] : -halfSize[axis];
            distance = std::min(distance, (side - from[axis]) / direction[axis]);
        }
    }
    return from + direction * distance;
}

[[nodiscard]] bool isNear(const Vec3& a, const Vec3& b, f32 tolerance)
{
    return glm::all(glm::lessThan(glm::abs(a - b), Vec3(tolerance)));
}

} // namespace

TEST_CASE("render::GpuReflections: a mirror shows the side of the room that its reflection meets")
{
    // A room whose walls say where they are: the color of a point is its position. The picture is not taken
    // from the middle, and the room is turned.
    ReflectionFixture fixture;
    const Vec3 halfSize(3.0f, 1.5f, 2.0f);
    const Vec3 eye(1.0f, -0.5f, 0.5f);
    const kay::math::Quat rotation = glm::angleAxis(0.6f, glm::normalize(Vec3(0.3f, 1.0f, 0.2f)));
    const Vec3 center(10.0f, 2.0f, -4.0f);
    ReflectionProbe& probe =
        fixture.add(center, halfSize,
                    [&](const Vec3& direction)
                    {
                        // The picture is turned as the world, the box is not.
                        return sideMet(halfSize, eye, glm::inverse(rotation) * direction) + 4.0f;
                    });
    probe.rotation = rotation;
    probe.position = center + rotation * eye;
    fixture.load();

    std::vector<ReflectionCase> cases;
    std::vector<Vec3> expected;
    for (const Vec3& from : {Vec3(0.0f), Vec3(-2.0f, -1.4f, 1.0f), Vec3(2.5f, 1.0f, -1.5f)})
    {
        for (const Vec3& normal : {Vec3(0.0f, 1.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, -1.0f)})
        {
            for (const Vec3& tilt : {Vec3(0.0f), Vec3(0.4f, 0.3f, 0.2f), Vec3(-0.5f, 0.6f, -0.3f)})
            {
                const Vec3 toCamera = glm::normalize(normal + tilt);
                cases.push_back(
                    {center + rotation * from, rotation * normal, rotation * toCamera, Vec3(1.0f), 0.0f});
                expected.push_back(sideMet(halfSize, from, glm::reflect(-toCamera, normal)) + 4.0f);
            }
        }
    }
    const std::vector<Vec3> results = fixture.run(cases);
    for (usize i = 0; i < results.size(); ++i)
    {
        CAPTURE(i);
        CAPTURE(results[i].x - expected[i].x);
        CAPTURE(results[i].y - expected[i].y);
        CAPTURE(results[i].z - expected[i].z);
        CHECK(isNear(results[i], expected[i], 0.08f)); // a few centimeters
    }
    CHECK(fixture.device->validationMessageCount() == 0);
}

TEST_CASE("render::GpuReflections: a point takes the smallest box that it is in, and its own side of a wall")
{
    ReflectionFixture fixture;
    const Vec3 red(8.0f, 0.5f, 0.5f);
    const Vec3 green(0.5f, 8.0f, 0.5f);
    const Vec3 blue(0.5f, 0.5f, 8.0f);
    const Vec3 ambient(1.0f);
    // Two rooms side by side, which share the wall at x = 2, and a corner of the first with its own.
    fixture.add(Vec3(0.0f), Vec3(2.0f, 1.5f, 2.0f), even(red));
    fixture.add(Vec3(4.0f, 0.0f, 0.0f), Vec3(2.0f, 1.5f, 1.9f), even(green));
    fixture.add(Vec3(-1.5f, 0.0f, 0.0f), Vec3(0.5f), even(blue));
    fixture.load();

    const Vec3 up(0.0f, 1.0f, 0.0f);
    const Vec3 left(-1.0f, 0.0f, 0.0f);
    const std::vector<Vec3> results = fixture.run({
        {{0.5f, -1.5f, 0.0f}, up, up, ambient, 0.0f},     // the floor of the first room
        {{-1.5f, 0.0f, 0.0f}, up, up, ambient, 0.0f},     // the corner
        {{1.95f, 0.0f, 0.0f}, left, left, ambient, 0.0f}, // the wall between them, on both sides
        {{2.05f, 0.0f, 0.0f}, -left, -left, ambient, 0.0f},
        {{2.25f, -1.5f, 0.0f}, up, up, ambient, 0.0f}, // through a door: all of the second one
        {{1.75f, -1.5f, 0.0f}, up, up, ambient, 0.0f}, // and half of it on this side
        {{0.0f, 9.0f, 0.0f}, up, up, ambient, 0.0f},   // outside
        {{6.25f, -1.5f, 0.0f}, up, up, ambient, 0.0f}, // where a box goes away, half of the ambient light
    });
    REQUIRE(results.size() == 8);
    CHECK(isNear(results[0], red, 0.05f));
    CHECK(isNear(results[1], blue, 0.05f));
    CHECK(isNear(results[2], red, 0.05f));
    CHECK(isNear(results[3], green, 0.05f));
    CHECK(isNear(results[4], green, 0.05f));
    CHECK(isNear(results[5], (red + green) * 0.5f, 0.05f));
    CHECK(isNear(results[6], ambient, 1e-4f));
    CHECK(isNear(results[7], (green + ambient) * 0.5f, 0.05f));
}

TEST_CASE(
    "render::GpuReflections: the rougher a surface, the more its reflection is as bright as what lights it")
{
    ReflectionFixture fixture;
    const Vec3 color(4.0f, 2.0f, 1.0f);
    const f32 luminance = glm::dot(color, Vec3(0.2126f, 0.7152f, 0.0722f));
    fixture.add(Vec3(0.0f), Vec3(2.0f), even(color), luminance);
    fixture.load();
    const Vec3 up(0.0f, 1.0f, 0.0f);
    const Vec3 dim(0.1f);
    const std::vector<Vec3> results = fixture.run({{Vec3(0.0f), up, up, dim, 0.0f},
                                                   {Vec3(0.0f), up, up, dim, 0.5f},
                                                   {Vec3(0.0f), up, up, dim, 0.75f},
                                                   {Vec3(0.0f), up, up, dim, 1.0f}});
    REQUIRE(results.size() == 4);
    CHECK(isNear(results[0], color, 0.03f));
    const Vec3 dimmed = color * (0.1f / luminance);
    CHECK(isNear(results[1], (color + dimmed) * 0.5f, 0.03f));
    // Then the color too: a lobe as wide as half of the room is what the ambient light already knows.
    CHECK(isNear(results[2], (glm::mix(color, dimmed, 0.84375f) + dim) * 0.5f, 0.03f));
    CHECK(isNear(results[3], dim, 1e-4f));
}

TEST_CASE(
    "render::GpuReflections: a frame gets the probes that it can see, and the nearest when they are many")
{
    ReflectionFixture fixture;
    fixture.images.push_back(fixture.imageOf(even(Vec3(1.0f))));
    constexpr u32 kCount = GpuReflections::kMaxVisible + 4;
    for (u32 i = 0; i < kCount; ++i) // in a row, each larger than the one before
    {
        ReflectionProbe& probe = fixture.probes.probes.emplace_back();
        probe.center = Vec3(0.0f, 0.0f, -3.0f * static_cast<f32>(i));
        probe.position = probe.center;
        probe.halfSize = Vec3(1.0f + 0.01f * static_cast<f32>(kCount - i));
        probe.fade = 0.0f;
        probe.luminance = 2.0f;
        probe.side = kSide;
        probe.image = kay::createGuid();
    }
    fixture.images.resize(kCount, fixture.images.front());
    fixture.load();
    std::vector<GpuReflectionProbe> table(GpuReflections::kMaxVisible);
    const std::span<std::byte> memory = std::as_writable_bytes(std::span(table));
    const auto frustumFrom = [](const Vec3& eye, const Vec3& target)
    {
        return kay::math::Frustum::fromViewProjection(kay::math::perspectiveReverseZ(1.0f, 1.0f, 0.1f) *
                                                      glm::lookAt(eye, target, Vec3(0.0f, 1.0f, 0.0f)));
    };
    const Vec3 eye(0.0f, 0.0f, 2.0f);
    REQUIRE(fixture.reflections->writeVisible(frustumFrom(eye, Vec3(0.0f)), eye, memory) ==
            GpuReflections::kMaxVisible);
    // The four that are farthest are left out, and the smallest comes first.
    CHECK(table.front().center.z == doctest::Approx(-3.0f * (GpuReflections::kMaxVisible - 1)));
    CHECK(table.back().center.z == doctest::Approx(0.0f));
    CHECK(table.front().fade > 0.0f); // the shader divides by it
    CHECK(table.front().inverseLuminance == doctest::Approx(0.5f));
    CHECK(table.front().lastLevel == 4.0f);
    // Away from them, none.
    CHECK(fixture.reflections->writeVisible(frustumFrom(eye, Vec3(0.0f, 0.0f, 50.0f)), eye, memory) == 0);
}

TEST_CASE("render::GpuReflections: the probes in use stay until the new ones are there")
{
    ReflectionFixture fixture;
    GpuReflections& reflections = *fixture.reflections;
    CHECK(reflections.isEmpty());
    fixture.add(Vec3(0.0f), Vec3(2.0f), even(Vec3(1.0f)));
    fixture.load();

    {
        const ExpectedErrors expectedErrors;
        // An image of another kind, and one that could not be read.
        u32 loading = reflections.begin(fixture.probes);
        auto wrong = std::make_shared<Image>(*fixture.images.front());
        wrong->format = kay::assets::PixelFormat::Bc7;
        reflections.setImage(loading, 0, wrong);
        CHECK_FALSE(reflections.isLoading());
        loading = reflections.begin(fixture.probes);
        reflections.setImage(loading, 0, nullptr);
        CHECK_FALSE(reflections.isLoading());
        reflections.waitForUploads();
        CHECK_FALSE(reflections.isEmpty());
    }
    // Those of an earlier begin are ignored.
    const u32 first = reflections.begin(fixture.probes);
    const u32 second = reflections.begin(fixture.probes);
    reflections.setImage(first, 0, fixture.images.front());
    CHECK(reflections.isLoading());
    reflections.setImage(second, 0, fixture.images.front());
    reflections.waitForUploads();
    CHECK_FALSE(reflections.isLoading());

    GpuReflections moved = std::move(reflections);
    CHECK_FALSE(moved.isEmpty());
    moved.begin({});
    moved.waitForUploads();
    CHECK(moved.isEmpty());
    CHECK(fixture.device->validationMessageCount() == 0);
}
