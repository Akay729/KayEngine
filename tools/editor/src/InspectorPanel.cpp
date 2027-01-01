// SPDX-License-Identifier: MIT
#include "InspectorPanel.h"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <string_view>
#include <utility>

#include <imgui.h>

#include "EditorDocument.h"
#include "LevelEdits.h"
#include "MeshPicker.h"
#include "Selection.h"
#include "kay/scene/Level.h"

namespace kay::editor
{
namespace
{

// The numbers that hold the tree together, which the Outliner changes, and the name that the light of a node
// does not use.
constexpr std::array<std::string_view, 3> kHiddenFields{"id", "parent", "light.name"};

constexpr std::string_view kInnerAngle = "light.innerConeAngle";

} // namespace

void InspectorPanel::draw(EditorDocument& document, const Selection& selection, MeshPicker& meshes)
{
    const std::optional<usize> active = scene::findNode(document.level(), selection.active());
    if (!ImGui::Begin(kWindowName) || !active)
    {
        ImGui::TextDisabled("Nothing is selected");
        ImGui::End();
        return;
    }
    scene::LevelNode node = document.level().nodes[*active];
    const bool hadLight = node.light.has_value();
    if (selection.nodes().size() > 1)
    {
        ImGui::TextDisabled("%zu are selected: this is the last one", selection.nodes().size());
    }

    PropertyGrid::Options options;
    options.hidden = kHiddenFields;
    options.chooseGuid = [&meshes](const FieldInfo&, Guid& mesh)
    {
        return meshes.drawCombo(mesh);
    };
    ImGui::PushID(static_cast<int>(node.id));
    const std::optional<PropertyEdit> edit = m_grid.draw(typeOf<scene::LevelNode>(), &node, options);
    ImGui::PopID();
    ImGui::End();
    if (!edit)
    {
        return;
    }

    if (node.light && !hadLight)
    {
        node.light = makeLight(assets::LightType::Point);
    }
    if (node.light)
    {
        // A spot fades before it ends: the angle that one is not changing follows the other.
        f32& inner = node.light->innerConeAngle;
        f32& outer = node.light->outerConeAngle;
        (edit->path == kInnerAngle ? outer : inner) =
            edit->path == kInnerAngle ? std::max(inner, outer) : std::min(inner, outer);
    }
    scene::Level next = document.level();
    if (const CatalogMesh* const mesh = meshes.catalog().find(node.mesh))
    {
        addModel(next, mesh->model);
    }
    const std::string field = edit->path.substr(edit->path.rfind('.') + 1);
    std::string name = std::format("Change {} of {}", field, node.name);
    std::string mergeKey = edit->continuous ? std::format("{}:{}", node.id, edit->path) : std::string();
    next.nodes[*active] = std::move(node);
    document.change(next, std::move(name), std::move(mergeKey));
}

} // namespace kay::editor
