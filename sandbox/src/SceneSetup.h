// SPDX-License-Identifier: MIT
#pragma once

// How the sandbox sets up a scene loaded with --scene: where its file is, how large it is, and where the
// camera starts. Compiled into the tests too (tests/sandbox/).

#include <filesystem>
#include <string_view>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::sandbox
{

// An axis-aligned box in world space, in meters. Empty until something is added to it.
struct Bounds
{
    math::Vec3 min{0.0f};
    math::Vec3 max{0.0f};
    bool empty = true;

    // Grows the box to hold `point`.
    void add(const math::Vec3& point);
    [[nodiscard]] math::Vec3 center() const { return (min + max) * 0.5f; }
    [[nodiscard]] math::Vec3 size() const { return max - min; }
};

// The file that --scene names: `argument` itself when that file exists (an absolute path, or one relative to
// the working folder), otherwise `argument` inside `scenesFolder` (bin/content/scenes/).
[[nodiscard]] std::filesystem::path resolveScenePath(std::string_view argument,
                                                     const std::filesystem::path& scenesFolder);

// The world-space box around the meshes of `asset` as its nodes place them: for each node with a mesh, the
// corners of the box around the mesh's vertices, carried by the node's world transform. Empty when no node
// has a mesh with vertices.
[[nodiscard]] Bounds sceneBounds(const assets::SceneAsset& asset);

// Where the camera starts, and the point it looks at.
struct StartingView
{
    math::Vec3 position{0.0f};
    math::Vec3 target{0.0f, 0.0f, -1.0f};
};

// Smallest width, depth and height, in meters, of a scene the camera starts inside: a room one can stand in.
inline constexpr f32 kMinWalkableSize = 2.0f;

// The view of a scene the camera starts with. Inside a room (bounds at least kMinWalkableSize on every
// side), the camera stands at the center of the box, which for a room is about at eye height, and looks along
// its longer horizontal side, towards -Z or -X. Around a smaller object it stands outside, in front, to the
// right and above, far enough for the whole box to fit in `verticalFov` (radians), and looks at its center.
// An empty box gives the view from the origin along -Z.
[[nodiscard]] StartingView startingView(const Bounds& bounds, f32 verticalFov);

} // namespace kay::sandbox
