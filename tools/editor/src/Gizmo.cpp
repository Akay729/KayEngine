// SPDX-License-Identifier: MIT
#include "Gizmo.h"

#include <array>
#include <cmath>

#include <imgui.h>
// After imgui.h, which it needs and does not include.
#include <ImGuizmo.h>

namespace kay::editor
{
namespace
{

// ImGuizmo goes back from the screen to the world through the far plane, which the camera of the engine has
// at infinity: it gets a projection that looks the same, with a far plane.
constexpr f32 kFarPlane = 10000.0f;

[[nodiscard]] math::Mat4 finiteProjection(const scene::Camera& camera, f32 aspect)
{
    const f32 scale = 1.0f / std::tan(camera.verticalFov * 0.5f);
    const f32 depth = kFarPlane / (camera.nearPlane - kFarPlane);
    math::Mat4 projection(0.0f);
    projection[0][0] = scale / aspect;
    projection[1][1] = scale;
    projection[2][2] = depth;
    projection[2][3] = -1.0f;
    projection[3][2] = camera.nearPlane * depth;
    return projection;
}

} // namespace

void Gizmo::beginFrame()
{
    ImGuizmo::BeginFrame();
}

bool Gizmo::draw(const scene::Camera& camera, const math::Vec2& origin, const math::Vec2& size, MoveTool tool,
                 const GizmoSettings& settings, bool enabled, math::Mat4& matrix)
{
    ImGuizmo::Enable(enabled);
    ImGuizmo::SetDrawlist();
    ImGuizmo::SetRect(origin.x, origin.y, size.x, size.y);
    ImGuizmo::SetOrthographic(false);
    const math::Mat4 view = camera.viewMatrix();
    const math::Mat4 projection = finiteProjection(camera, size.x / size.y);

    ImGuizmo::OPERATION operation = ImGuizmo::TRANSLATE;
    f32 step = settings.translateStep;
    if (tool == MoveTool::Rotate)
    {
        operation = ImGuizmo::ROTATE;
        step = settings.rotateStep;
    }
    else if (tool == MoveTool::Scale)
    {
        operation = ImGuizmo::SCALE;
        step = settings.scaleStep;
    }
    const std::array<f32, 3> steps{step, step, step};
    return ImGuizmo::Manipulate(&view[0][0], &projection[0][0], operation,
                                settings.local ? ImGuizmo::LOCAL : ImGuizmo::WORLD, &matrix[0][0], nullptr,
                                settings.snap ? steps.data() : nullptr);
}

bool Gizmo::isHeld()
{
    return ImGuizmo::IsUsing();
}

bool Gizmo::isHovered()
{
    return ImGuizmo::IsOver();
}

} // namespace kay::editor
