// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <vector>

#include "Gizmo.h"
#include "Markers.h"
#include "NodeMove.h"
#include "kay/core/Types.h"
#include "kay/render/Renderer.h"
#include "kay/scene/Level.h"

namespace kay::editor
{

class LevelScene;
class Selection;
class ViewportPanel;

// What one does in the 3D view: choosing what one clicks, moving it with the gizmo, and the bar with the
// tools. The keys work wherever the pointer is, when nobody is typing: W, E and R take a tool, F puts the
// camera in front of what is chosen, Escape chooses nothing. Ctrl with a click adds to what is chosen, or
// takes away from it; held while the gizmo moves, it turns the steps on, or off when they are on.
class ViewportTools
{
public:
    // What draw works with, in this frame.
    struct View
    {
        const scene::Level& level;
        LevelScene& scene; // which shows the level
        const ViewportPanel& panel;
        render::Renderer& renderer; // the one that draws the image of the panel, after draw
        bool inputFree = true;      // not while the camera has the mouse and the keys
    };

    // Between ViewportPanel::begin and end. The poses that the gizmo has just given to the nodes that are
    // chosen: none in most frames.
    [[nodiscard]] std::vector<NodePose> draw(const View& view, Selection& selection, GizmoSettings& settings);

    // Whether somebody holds the gizmo: all the poses since they took it are one movement, whose number is
    // another for each.
    [[nodiscard]] bool isMoving() const { return m_move.has_value(); }
    [[nodiscard]] u32 movement() const { return m_movement; }
    [[nodiscard]] MoveTool tool() const { return m_tool; }

private:
    // A click whose answer has not come yet.
    struct Click
    {
        Ray ray;
        f32 pixelAngle = 0.0f;
        bool adds = false;
        u32 generation = 0; // of the LevelScene: after another the answer means nothing
    };

    void handleKeys(const View& view, Selection& selection);
    void drawBar(const ViewportPanel& panel, GizmoSettings& settings);
    [[nodiscard]] std::vector<NodePose> drawGizmo(const View& view, const Selection& selection,
                                                  const GizmoSettings& settings);
    void handleClick(const View& view, Selection& selection);

    MoveTool m_tool = MoveTool::Translate;
    std::optional<NodeMove> m_move; // while somebody holds the gizmo
    u32 m_movement = 0;
    math::Mat4 m_pivot{1.0f}; // of the gizmo, as it left it
    std::optional<Click> m_click;
};

} // namespace kay::editor
