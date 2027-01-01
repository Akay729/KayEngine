// SPDX-License-Identifier: MIT
#pragma once

#include "NodeMove.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/scene/Camera.h"

namespace kay::editor
{

// How the gizmo moves things: chosen in the bar of the 3D view, and remembered (EditorPreferences).
struct GizmoSettings
{
    bool local = false;        // along the axes of the node, and not those of the world; a scale always is
    bool snap = false;         // by whole steps
    f32 translateStep = 0.25f; // meters
    f32 rotateStep = 15.0f;    // degrees
    f32 scaleStep = 0.1f;

    [[nodiscard]] bool operator==(const GizmoSettings& other) const = default;
};

// The handles that move what is chosen: ImGuizmo, which only Gizmo.cpp knows.
class Gizmo
{
public:
    // At the beginning of each ImGui frame, before any window.
    static void beginFrame();
    // Draws the handles at `matrix` over an image that `camera` sees, which is at `origin`, `size` large, in
    // the ImGui window that is being drawn. True when they are being moved and `matrix` has changed: never
    // without `enabled`, when they are gray.
    static bool draw(const scene::Camera& camera, const math::Vec2& origin, const math::Vec2& size,
                     MoveTool tool, const GizmoSettings& settings, bool enabled, math::Mat4& matrix);
    // Whether somebody holds a handle, and whether the pointer is over one: as of the last draw.
    [[nodiscard]] static bool isHeld();
    [[nodiscard]] static bool isHovered();
};

} // namespace kay::editor
