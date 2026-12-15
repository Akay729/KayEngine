// SPDX-License-Identifier: MIT
#pragma once

// The debug drawing: lines, boxes, spheres, cones, arrows, frustums and labels over the 3D image, to see what
// a program works with and its scene does not show.

#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/render/RenderView.h"

namespace kay::render
{

// A color of the debug drawing, as the screen shows it (sRGB): neither the exposure nor the tonemapping
// changes it.
struct DebugColor
{
    u8 red = 255;
    u8 green = 255;
    u8 blue = 255;

    friend bool operator==(const DebugColor&, const DebugColor&) = default;
};

// A few that stand out from a scene and from each other.
inline constexpr DebugColor kDebugWhite{255, 255, 255};
inline constexpr DebugColor kDebugRed{255, 64, 64};
inline constexpr DebugColor kDebugGreen{64, 255, 96};
inline constexpr DebugColor kDebugBlue{80, 144, 255};
inline constexpr DebugColor kDebugYellow{255, 224, 64};
inline constexpr DebugColor kDebugCyan{64, 240, 255};

struct DebugLine
{
    math::Vec3 from{0.0f}; // world space, meters
    math::Vec3 to{0.0f};
    DebugColor color;
};

// A text beside a point of the world, drawn by drawDebugLabels.
struct DebugLabel
{
    math::Vec3 position{0.0f}; // world space, meters
    std::string text;          // UTF-8
    DebugColor color;
};

// Collects the shapes to draw over the 3D image. Any part of the program that has one adds to it, from any
// thread; Renderer::addFrame, which receives it, draws it. What is behind the surfaces of the scene is hidden
// by them. Everything is made of lines one pixel wide.
//
// A shape added with `seconds` at 0, the default, is in the next frame only: to keep it on screen, add it
// again every frame. With more, it stays for that long from the first frame that draws it, by the clock of
// RenderView::deltaSeconds: for what happens in an instant, such as a collision.
//
//     debugDraw.box(bounds, kDebugGreen);                  // in this frame
//     debugDraw.arrow(point, point + normal, kDebugRed, 2.0f); // for two seconds
class DebugDraw
{
public:
    // The most lines and labels it keeps: beyond them, the new ones are lost, with a warning in the log. A
    // program that adds shapes without drawing frames, for example while its window is minimized, stops here.
    static constexpr usize kMaxLines = usize{1} << 18;
    static constexpr usize kMaxLabels = 4096;

    DebugDraw() = default;
    ~DebugDraw() = default;
    DebugDraw(const DebugDraw&) = delete;
    DebugDraw& operator=(const DebugDraw&) = delete;
    DebugDraw(DebugDraw&&) = delete;
    DebugDraw& operator=(DebugDraw&&) = delete;

    void line(const math::Vec3& from, const math::Vec3& to, DebugColor color, f32 seconds = 0.0f);
    // The 12 edges of the box; nothing for an empty one.
    void box(const math::Aabb& box, DebugColor color, f32 seconds = 0.0f);
    // The same, carried by `world`, which can turn it: the box of a mesh where an instance places it.
    void box(const math::Mat4& world, const math::Aabb& box, DebugColor color, f32 seconds = 0.0f);
    // Three circles around the center, one for each axis.
    void sphere(const math::Sphere& sphere, DebugColor color, f32 seconds = 0.0f);
    // The sides of a cone, `length` meters long, at `halfAngle` radians from `axis`, a unit vector, and the
    // circle where they end: what a spot light reaches.
    void cone(const math::Vec3& apex, const math::Vec3& axis, f32 halfAngle, f32 length, DebugColor color,
              f32 seconds = 0.0f);
    // A line with a head at `to`.
    void arrow(const math::Vec3& from, const math::Vec3& to, DebugColor color, f32 seconds = 0.0f);
    // What the camera whose view and projection are in `clipFromWorld` sees (math::Frustum), up to `distance`
    // meters along its axis: the rectangle of its near plane, the one at that distance, and the four edges
    // between them.
    void frustum(const math::Mat4& clipFromWorld, f32 distance, DebugColor color, f32 seconds = 0.0f);
    // A text at `position`. The lines of the scene do not hide it.
    void label(const math::Vec3& position, std::string_view text, DebugColor color, f32 seconds = 0.0f);

    // Forgets every shape, those on screen too.
    void clear();

    // For whoever draws it, Renderer::addFrame or a test, once per frame: takes in the shapes added since the
    // last call, and lets go those whose time is over, `deltaSeconds` after the last call. lines and labels
    // then give the ones of the frame, unchanged until the next call, for the thread that draws.
    void beginFrame(f32 deltaSeconds);
    [[nodiscard]] std::span<const DebugLine> lines() const { return m_shown.lines; }
    [[nodiscard]] std::span<const DebugLabel> labels() const { return m_shown.labels; }

private:
    // Shapes and, for each, the seconds it still has.
    struct Shapes
    {
        std::vector<DebugLine> lines;
        std::vector<f32> lineSeconds;
        std::vector<DebugLabel> labels;
        std::vector<f32> labelSeconds;

        void clear();
    };

    // Adds the lines of a shape together, so that another thread's do not come in between.
    void add(std::span<const DebugLine> lines, f32 seconds);

    Shapes m_shown; // of the current frame: only beginFrame and clear change it
    std::mutex m_mutex;
    Shapes m_added;        // since the last beginFrame; guarded by m_mutex
    bool m_lost = false;   // shapes lost to the limits since the last beginFrame; guarded by m_mutex
    bool m_warned = false; // the limits were reached in the last frame too, and the log said so
};

// Draws `labels` with ImGui, beside their points as `camera` sees them, behind ImGui's windows. Within a
// frame of ImGui, after Renderer::addFrame has brought the labels to this frame and before
// ImGuiRenderer::addPass.
void drawDebugLabels(std::span<const DebugLabel> labels, const RenderCamera& camera);

} // namespace kay::render
