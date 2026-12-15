// SPDX-License-Identifier: MIT
// The debug drawing: the lines of each shape and how long they stay (render::DebugDraw), the labels drawn
// with ImGui, without a GPU; the pass "DebugDraw" on a depth of the test, and the lines over the final image.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>

#include "ScopedLogLevel.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/render/DebugDraw.h"
#include "kay/render/DebugDrawPass.h"
#include "kay/render/FrameConstantsBuffer.h"
#include "kay/render/GBufferPass.h"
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
using kay::u8;
using kay::usize;
using kay::math::Aabb;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::math::Vec4;
using kay::render::DebugColor;
using kay::render::DebugDraw;
using kay::render::DebugDrawPass;
using kay::render::DebugLine;
using kay::render::FrameConstantsBuffer;
using kay::render::GraphTexture;
using kay::render::RenderCamera;
using kay::render::RenderGraph;
using kay::render::TexturePool;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::TextureUsage;

constexpr DebugColor kColor{200, 100, 50};

// The lines that `draw` adds to an empty DebugDraw, as a frame shows them.
template <typename Draw>
[[nodiscard]] std::vector<DebugLine> linesOf(Draw draw)
{
    DebugDraw debugDraw;
    draw(debugDraw);
    debugDraw.beginFrame(0.0f);
    const std::span<const DebugLine> lines = debugDraw.lines();
    return {lines.begin(), lines.end()};
}

[[nodiscard]] Aabb box(const Vec3& min, const Vec3& max)
{
    Aabb result;
    result.expand(min);
    result.expand(max);
    return result;
}

void checkNear(const Vec3& actual, const Vec3& expected, f32 tolerance = 1e-5f)
{
    CAPTURE(actual.x);
    CAPTURE(actual.y);
    CAPTURE(actual.z);
    CAPTURE(expected.x);
    CAPTURE(expected.y);
    CAPTURE(expected.z);
    CHECK(glm::length(actual - expected) <= tolerance);
}

// A camera in the origin that looks along -Z, with a square image of 90 degrees and the near plane at 0.1 m.
[[nodiscard]] RenderCamera frontCamera()
{
    RenderCamera camera;
    camera.nearPlane = 0.1f;
    camera.projection = kay::math::perspectiveReverseZ(kay::math::radians(90.0f), 1.0f, camera.nearPlane);
    return camera;
}

} // namespace

TEST_CASE("render::DebugDraw: each shape is made of its lines")
{
    const Aabb bounds = box(Vec3(-1.0f, 0.0f, 2.0f), Vec3(1.0f, 3.0f, 6.0f));
    CHECK(linesOf([](DebugDraw& draw) { draw.line(Vec3(0.0f), Vec3(1.0f), kColor); }).size() == 1);
    CHECK(linesOf([&](DebugDraw& draw) { draw.box(bounds, kColor); }).size() == 12);
    CHECK(linesOf([](DebugDraw& draw) { draw.sphere({Vec3(0.0f), 1.0f}, kColor); }).size() == 96);
    CHECK(linesOf([](DebugDraw& draw) { draw.cone(Vec3(0.0f), Vec3(0.0f, -1.0f, 0.0f), 0.5f, 2.0f, kColor); })
              .size() == 40);
    CHECK(linesOf([](DebugDraw& draw) { draw.arrow(Vec3(0.0f), Vec3(1.0f), kColor); }).size() == 5);
    CHECK(linesOf([](DebugDraw& draw) { draw.frustum(Mat4(1.0f), 1.0f, kColor); }).size() == 12);
    // Nothing to draw: a box that holds nothing, an arrow that points nowhere.
    CHECK(linesOf([](DebugDraw& draw) { draw.box(Aabb{}, kColor); }).empty());
    CHECK(linesOf([](DebugDraw& draw) { draw.arrow(Vec3(1.0f), Vec3(1.0f), kColor); }).empty());

    for (const DebugLine& line : linesOf([&](DebugDraw& draw) { draw.box(bounds, kColor); }))
    {
        CHECK(line.color == kColor);
    }
}

TEST_CASE("render::DebugDraw: the edges of a box join its corners, where the transform takes them")
{
    const Aabb bounds = box(Vec3(-1.0f, 0.0f, 2.0f), Vec3(1.0f, 3.0f, 6.0f));
    // A quarter turn around Y, which takes X to -Z and Z to X, then a shift.
    const Mat4 world = glm::translate(Mat4(1.0f), Vec3(10.0f, 20.0f, 30.0f)) *
                       glm::rotate(Mat4(1.0f), kay::math::radians(90.0f), Vec3(0.0f, 1.0f, 0.0f));
    Aabb drawn;
    f32 length = 0.0f;
    for (const DebugLine& line : linesOf([&](DebugDraw& draw) { draw.box(world, bounds, kColor); }))
    {
        drawn.expand(line.from);
        drawn.expand(line.to);
        // Each edge is along an axis.
        const Vec3 edge = glm::abs(line.to - line.from);
        CHECK(std::max({edge.x, edge.y, edge.z}) == doctest::Approx(edge.x + edge.y + edge.z).epsilon(1e-5));
        length += glm::length(edge);
    }
    checkNear(drawn.min, Vec3(12.0f, 20.0f, 29.0f), 1e-4f);
    checkNear(drawn.max, Vec3(16.0f, 23.0f, 31.0f), 1e-4f);
    CHECK(length == doctest::Approx(4.0f * (2.0f + 3.0f + 4.0f)).epsilon(1e-5));
}

TEST_CASE("render::DebugDraw: a sphere and a cone have their size")
{
    const Vec3 center(1.0f, 2.0f, 3.0f);
    Aabb reached;
    for (const DebugLine& line : linesOf([&](DebugDraw& draw) { draw.sphere({center, 2.5f}, kColor); }))
    {
        CHECK(glm::length(line.from - center) == doctest::Approx(2.5f).epsilon(1e-5));
        CHECK(glm::length(line.to - center) == doctest::Approx(2.5f).epsilon(1e-5));
        reached.expand(line.from);
    }
    checkNear(reached.min, center - Vec3(2.5f), 1e-4f);
    checkNear(reached.max, center + Vec3(2.5f), 1e-4f);

    // A slanted cone and a vertical one: every point of the rim is at the length of the sides, and at their
    // angle from the axis.
    for (const Vec3& axis : {glm::normalize(Vec3(0.3f, -0.9f, 0.2f)), Vec3(0.0f, -1.0f, 0.0f)})
    {
        u32 fromApex = 0;
        for (const DebugLine& line :
             linesOf([&](DebugDraw& draw) { draw.cone(center, axis, 0.6f, 4.0f, kColor); }))
        {
            const Vec3 side = line.to - center;
            CHECK(glm::length(side) == doctest::Approx(4.0f).epsilon(1e-5));
            CHECK(glm::dot(side, axis) == doctest::Approx(4.0f * std::cos(0.6f)).epsilon(1e-5));
            fromApex += line.from == center ? 1u : 0u;
        }
        CHECK(fromApex == 8u);
    }
}

TEST_CASE("render::DebugDraw: the frustum of a camera ends at the corners of its image")
{
    const Mat4 view = glm::lookAt(Vec3(3.0f, 2.0f, 1.0f), Vec3(-1.0f, 0.5f, -4.0f), Vec3(0.0f, 1.0f, 0.0f));
    const Mat4 projection = kay::math::perspectiveReverseZ(kay::math::radians(50.0f), 1.6f, 0.25f);
    const Mat4 clipFromWorld = projection * view;
    u32 nearCorners = 0;
    u32 farCorners = 0;
    for (const DebugLine& line : linesOf([&](DebugDraw& draw) { draw.frustum(clipFromWorld, 8.0f, kColor); }))
    {
        for (const Vec3& corner : {line.from, line.to})
        {
            const Vec4 clip = clipFromWorld * Vec4(corner, 1.0f);
            CHECK(std::abs(clip.x / clip.w) == doctest::Approx(1.0f).epsilon(1e-4));
            CHECK(std::abs(clip.y / clip.w) == doctest::Approx(1.0f).epsilon(1e-4));
            // w is the distance along the axis of the camera: the near plane, or 8 m beyond it.
            const bool onNearPlane = std::abs(clip.w - 0.25f) < 1e-3f;
            const bool atTheEnd = std::abs(clip.w - 8.25f) < 1e-3f;
            CHECK(onNearPlane != atTheEnd);
            nearCorners += onNearPlane ? 1u : 0u;
            farCorners += atTheEnd ? 1u : 0u;
        }
    }
    // Three edges meet in each of the eight corners.
    CHECK(nearCorners == 12u);
    CHECK(farCorners == 12u);
}

TEST_CASE("render::DebugDraw: a shape stays for its time")
{
    DebugDraw draw;
    draw.line(Vec3(0.0f), Vec3(1.0f), kColor);
    draw.line(Vec3(0.0f), Vec3(2.0f), kColor, 2.0f);
    draw.label(Vec3(0.0f), "now", kColor);
    draw.label(Vec3(0.0f), "two seconds", kColor, 2.0f);
    CHECK(draw.lines().empty()); // only a frame takes them in

    // The time that passed before the first frame that draws them does not count.
    draw.beginFrame(5.0f);
    CHECK(draw.lines().size() == 2);
    CHECK(draw.labels().size() == 2);
    for (u32 frame = 0; frame < 3; ++frame)
    {
        draw.beginFrame(0.5f);
        CAPTURE(frame);
        REQUIRE(draw.lines().size() == 1);
        CHECK(draw.lines()[0].to == Vec3(2.0f));
        REQUIRE(draw.labels().size() == 1);
        CHECK(draw.labels()[0].text == "two seconds");
    }
    draw.beginFrame(0.5f);
    CHECK(draw.lines().empty());
    CHECK(draw.labels().empty());

    // A clock that stands still does not keep what was for one frame.
    draw.line(Vec3(0.0f), Vec3(1.0f), kColor);
    draw.line(Vec3(0.0f), Vec3(2.0f), kColor, 1.0f);
    draw.beginFrame(0.0f);
    CHECK(draw.lines().size() == 2);
    draw.beginFrame(0.0f);
    CHECK(draw.lines().size() == 1);

    draw.line(Vec3(0.0f), Vec3(3.0f), kColor, 1.0f);
    draw.clear();
    CHECK(draw.lines().empty());
    draw.beginFrame(0.0f);
    CHECK(draw.lines().empty());
}

TEST_CASE("render::DebugDraw: it stops at its limit and goes on once there is room")
{
    DebugDraw draw;
    const kay::tests::ScopedLogLevel quiet(kay::LogLevel::Off); // the warning is expected
    for (usize i = 0; i < DebugDraw::kMaxLines / 12 + 100; ++i)
    {
        draw.box(box(Vec3(0.0f), Vec3(1.0f)), kColor, 1.0f);
    }
    draw.beginFrame(0.0f);
    // Whole boxes only.
    CHECK(draw.lines().size() == DebugDraw::kMaxLines / 12 * 12);
    draw.box(box(Vec3(0.0f), Vec3(1.0f)), kColor);
    draw.beginFrame(0.5f);
    CHECK(draw.lines().size() <= DebugDraw::kMaxLines);
    draw.line(Vec3(0.0f), Vec3(7.0f), kColor);
    draw.beginFrame(0.5f);
    REQUIRE(draw.lines().size() == 1);
    CHECK(draw.lines()[0].to == Vec3(7.0f));
}

TEST_CASE("render::DebugDraw: more threads can add at the same time")
{
    constexpr u32 kThreads = 8;
    constexpr u32 kBoxes = 500;
    DebugDraw draw;
    {
        std::vector<std::jthread> threads;
        for (u32 thread = 0; thread < kThreads; ++thread)
        {
            threads.emplace_back(
                [&draw, thread]
                {
                    for (u32 i = 0; i < kBoxes; ++i)
                    {
                        draw.box(box(Vec3(0.0f), Vec3(1.0f)), DebugColor{static_cast<u8>(thread), 0, 0});
                    }
                });
        }
    }
    draw.beginFrame(0.0f);
    REQUIRE(draw.lines().size() == usize{kThreads} * kBoxes * 12);
    // The lines of a shape stay together.
    u32 mixed = 0;
    for (usize i = 0; i < draw.lines().size(); ++i)
    {
        mixed += draw.lines()[i].color == draw.lines()[i / 12 * 12].color ? 0u : 1u;
    }
    CHECK(mixed == 0u);
}

TEST_CASE("render::DebugDraw: ImGui draws a label beside its point, when the camera sees the point")
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(200.0f, 200.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // the fonts need no texture here
    const RenderCamera camera = frontCamera();
    constexpr DebugColor kTextColor{10, 200, 30};
    const ImU32 textColor = IM_COL32(kTextColor.red, kTextColor.green, kTextColor.blue, 255);

    // The top-left corner of the text of each label, or nullopt when nothing is drawn.
    const auto drawn = [&](const Vec3& position) -> std::optional<ImVec2>
    {
        const std::vector<kay::render::DebugLabel> labels = {{position, "Lamp", kTextColor}};
        ImGui::NewFrame();
        kay::render::drawDebugLabels(labels, camera);
        std::optional<ImVec2> corner;
        u32 shadowVertices = 0;
        for (const ImDrawVert& vertex : ImGui::GetBackgroundDrawList()->VtxBuffer)
        {
            if (vertex.col != textColor)
            {
                ++shadowVertices; // the dark copy behind the text
                continue;
            }
            corner = corner ? ImVec2(std::min(corner->x, vertex.pos.x), std::min(corner->y, vertex.pos.y))
                            : vertex.pos;
        }
        ImGui::EndFrame();
        CHECK(shadowVertices == (corner ? 16u : 0u)); // four letters, four vertices each
        return corner;
    };

    // In the middle of the image, and a quarter of the way from its top-right corner: the text starts a few
    // pixels to the right of the point, on its row.
    for (const auto& [position, pixel] : {std::pair{Vec3(0.0f, 0.0f, -2.0f), ImVec2(100.0f, 100.0f)},
                                          std::pair{Vec3(0.5f, 0.5f, -1.0f), ImVec2(150.0f, 50.0f)}})
    {
        CAPTURE(position.x);
        const std::optional<ImVec2> corner = drawn(position);
        REQUIRE(corner.has_value());
        CHECK(corner->x - pixel.x >= 6.0f);
        CHECK(corner->x - pixel.x <= 9.0f);
        CHECK(corner->y - pixel.y >= 0.0f);
        CHECK(corner->y - pixel.y <= 6.0f);
    }
    // Behind the camera, nearer than its near plane, and far outside the image.
    CHECK_FALSE(drawn(Vec3(0.0f, 0.0f, 2.0f)).has_value());
    CHECK_FALSE(drawn(Vec3(0.0f, 0.0f, -0.05f)).has_value());
    CHECK_FALSE(drawn(Vec3(100.0f, 0.0f, -1.0f)).has_value());
    ImGui::DestroyContext();
}
