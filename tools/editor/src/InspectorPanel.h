// SPDX-License-Identifier: MIT
#pragma once

#include "PropertyGrid.h"

namespace kay::editor
{

class EditorDocument;
class MeshPicker;
class Selection;

// The window with the fields of the active node, built from the description of scene::LevelNode: what the
// user changes there is a step of the document.
class InspectorPanel
{
public:
    static constexpr const char* kWindowName = "Inspector";

    void draw(EditorDocument& document, const Selection& selection, MeshPicker& meshes);

private:
    PropertyGrid m_grid;
};

} // namespace kay::editor
