// SPDX-License-Identifier: MIT
#include "ViewportTools.h"

#include <array>
#include <cmath>
#include <limits>

#include <imgui.h>

#include "LevelScene.h"
#include "Selection.h"
#include "ViewportPanel.h"
#include "kay/scene/Components.h"
#include "kay/scene/World.h"

namespace kay::editor
{
namespace
{

constexpr f32 kBarMargin = 8.0f;  // from the corner of the image, in ImGui's units
constexpr f32 kStepWidth = 70.0f; // of the field with the step
// Around what is chosen, so that F does not put the camera inside a small thing or a light.
constexpr f32 kMinFocusRadius = 0.5f; // meters

// Puts the camera in front of `bounds`, looking where it looked.
void lookAt(scene::Camera& camera, const math::Aabb& bounds)
{
    const f32 radius = std::max(0.5f * glm::length(bounds.size()), kMinFocusRadius);
    const f32 distance = radius / std::sin(0.5f * camera.verticalFov);
    const math::Vec3 forward = -math::Vec3(glm::inverse(camera.viewMatrix())[2]);
    camera.position = bounds.center() - forward * distance;
}

// A button that stays lit while `chosen`. True when it is clicked.
[[nodiscard]] bool toolButton(const char* label, bool chosen, const char* help)
{
    if (chosen)
    {
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    }
    const bool clicked = ImGui::Button(label);
    if (chosen)
    {
        ImGui::PopStyleColor();
    }
    ImGui::SetItemTooltip("%s", help);
    return clicked;
}

} // namespace

std::vector<NodePose> ViewportTools::draw(const View& view, Selection& selection, GizmoSettings& settings)
{
    if (view.inputFree)
    {
        handleKeys(view, selection);
    }
    if (!view.panel.isVisible())
    {
        m_move.reset();
        return {};
    }
    drawBar(view.panel, settings);
    std::vector<NodePose> poses = drawGizmo(view, selection, settings);
    handleClick(view, selection);
    return poses;
}

void ViewportTools::handleKeys(const View& view, Selection& selection)
{
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || io.KeyCtrl || io.KeyAlt || io.KeySuper || isMoving() || ImGui::IsAnyItemActive())
    {
        return;
    }
    const std::array<std::pair<ImGuiKey, MoveTool>, 3> tools{{
        {ImGuiKey_W, MoveTool::Translate},
        {ImGuiKey_E, MoveTool::Rotate},
        {ImGuiKey_R, MoveTool::Scale},
    }};
    for (const auto& [key, tool] : tools)
    {
        if (ImGui::IsKeyPressed(key, false))
        {
            m_tool = tool;
        }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F, false))
    {
        const math::Aabb bounds = selectionBounds(view.level, view.scene, selection);
        if (!bounds.isEmpty())
        {
            lookAt(view.scene.camera(), bounds);
        }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        selection.clear();
    }
}

void ViewportTools::drawBar(const ViewportPanel& panel, GizmoSettings& settings)
{
    ImGui::SetCursorScreenPos(ImVec2(panel.origin().x + kBarMargin, panel.origin().y + kBarMargin));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_PopupBg));
    if (ImGui::BeginChild("Tools", ImVec2(0.0f, 0.0f),
                          ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY |
                              ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar))
    {
        if (toolButton("Move", m_tool == MoveTool::Translate, "Move (W)"))
        {
            m_tool = MoveTool::Translate;
        }
        ImGui::SameLine();
        if (toolButton("Rotate", m_tool == MoveTool::Rotate, "Rotate (E)"))
        {
            m_tool = MoveTool::Rotate;
        }
        ImGui::SameLine();
        if (toolButton("Scale", m_tool == MoveTool::Scale, "Scale (R), along the axes of the node"))
        {
            m_tool = MoveTool::Scale;
        }
        ImGui::SameLine();
        if (ImGui::Button(settings.local ? "Local###axes" : "World###axes"))
        {
            settings.local = !settings.local;
        }
        ImGui::SetItemTooltip("Whose axes the gizmo has: those of the node, or those of the world");
        ImGui::SameLine();
        ImGui::Checkbox("Snap", &settings.snap);
        ImGui::SetItemTooltip("Move by whole steps: Ctrl does the opposite while it is held");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(kStepWidth);
        switch (m_tool)
        {
            case MoveTool::Translate:
                ImGui::DragFloat("##step", &settings.translateStep, 0.01f, 0.001f, 100.0f, "%.3g m",
                                 ImGuiSliderFlags_AlwaysClamp);
                break;
            case MoveTool::Rotate:
                ImGui::DragFloat("##step", &settings.rotateStep, 0.5f, 0.1f, 180.0f, "%.3g deg",
                                 ImGuiSliderFlags_AlwaysClamp);
                break;
            case MoveTool::Scale:
                ImGui::DragFloat("##step", &settings.scaleStep, 0.01f, 0.001f, 10.0f, "%.3g",
                                 ImGuiSliderFlags_AlwaysClamp);
                break;
        }
        ImGui::SetItemTooltip("A step");
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

std::vector<NodePose> ViewportTools::drawGizmo(const View& view, const Selection& selection,
                                               const GizmoSettings& settings)
{
    const std::optional<usize> active = scene::findNode(view.level, selection.active());
    if (!active)
    {
        m_move.reset();
        return {};
    }
    if (!m_move)
    {
        const auto* const mesh =
            view.scene.scene().world().get<scene::MeshInstance>(view.scene.entity(selection.active()));
        m_pivot = gizmoMatrix(worldMatrix(view.level, *active), m_tool,
                              mesh != nullptr ? mesh->bounds() : math::Aabb{});
    }
    GizmoSettings used = settings;
    used.snap = settings.snap != ImGui::GetIO().KeyCtrl;
    const math::Mat4 before = m_pivot;
    const bool moved = Gizmo::draw(view.scene.camera(), view.panel.origin(), view.panel.size(), m_tool, used,
                                   view.inputFree, m_pivot);
    if (!Gizmo::isHeld())
    {
        m_move.reset();
        return {};
    }
    if (!m_move)
    {
        m_move.emplace(view.level, selection.roots(view.level), m_tool, before);
        ++m_movement;
    }
    return moved ? m_move->posesAt(m_pivot) : std::vector<NodePose>();
}

void ViewportTools::handleClick(const View& view, Selection& selection)
{
    if (const std::optional<render::PickResult> hit = view.renderer.takePick(); hit && m_click)
    {
        const Click click = *m_click;
        m_click.reset();
        if (click.generation == view.scene.generation())
        {
            const f32 distance = hit->id ? glm::length(hit->position - click.ray.origin)
                                         : std::numeric_limits<f32>::infinity();
            const std::optional<u32> marker =
                findMarker(view.level, view.scene, click.ray, click.pixelAngle, distance);
            const u32 node = marker ? *marker : (hit->id ? view.scene.nodeOf(*hit->id) : 0);
            if (click.adds)
            {
                if (node != 0)
                {
                    selection.toggle(node);
                }
            }
            else if (node != 0)
            {
                selection.set(node);
            }
            else
            {
                selection.clear();
            }
        }
    }

    const bool onGizmo = !selection.isEmpty() && (Gizmo::isHovered() || Gizmo::isHeld());
    if (!view.inputFree || !view.panel.isHovered() || onGizmo || m_click ||
        !ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        return;
    }
    const ImGuiIO& io = ImGui::GetIO();
    const platform::Extent2D image = view.panel.imageSize();
    const math::Vec2 pixels(static_cast<f32>(image.width), static_cast<f32>(image.height));
    const math::Vec2 pixel =
        (math::Vec2(io.MousePos.x, io.MousePos.y) - view.panel.origin()) * pixels / view.panel.size();
    const scene::Camera& camera = view.scene.camera();
    Click& click = m_click.emplace();
    click.ray = rayThrough(camera, pixel, image);
    click.pixelAngle = 2.0f * std::tan(0.5f * camera.verticalFov) / pixels.y;
    click.adds = io.KeyCtrl;
    click.generation = view.scene.generation();
    view.renderer.pick(pixel);
}

} // namespace kay::editor
