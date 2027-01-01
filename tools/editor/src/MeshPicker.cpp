// SPDX-License-Identifier: MIT
#include "MeshPicker.h"

#include <algorithm>
#include <optional>
#include <utility>

#include <imgui.h>

#include "OutlinerPanel.h"
#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedIndex.h"
#include "kay/core/Log.h"
#include "kay/io/FileSystem.h"

namespace kay::editor
{
namespace
{

constexpr f32 kChoicesWidth = 300.0f; // in ImGui's units
constexpr f32 kChoicesHeight = 400.0f;

} // namespace

MeshCatalog::MeshCatalog(const io::FileSystem& files, std::string cookedFolder)
    : m_files(files), m_cookedFolder(std::move(cookedFolder))
{
}

void MeshCatalog::refresh()
{
    m_meshes.clear();
    const std::optional<assets::CookedIndex> index = assets::CookedIndex::load(m_files, m_cookedFolder);
    if (!index)
    {
        logWarn("There are no cooked files to choose a mesh from: kay-cook makes them");
        return;
    }
    for (const assets::CookedSource& source : index->sources())
    {
        if (source.kind != assets::CookedKind::Scene)
        {
            continue;
        }
        const std::optional<assets::CookedScene> scene =
            assets::openCookedScene(m_files, m_cookedFolder, source.guid);
        for (usize i = 0; scene && i < scene->meshes.size(); ++i)
        {
            const assets::SceneMesh& mesh = scene->asset.meshes[i];
            m_meshes.push_back({scene->meshes[i], mesh.name, mesh.bounds, {source.guid, source.path}});
        }
    }
}

const CatalogMesh* MeshCatalog::find(const Guid& guid) const
{
    const auto found = std::ranges::find(m_meshes, guid, &CatalogMesh::guid);
    return found == m_meshes.end() ? nullptr : &*found;
}

void MeshPicker::refresh()
{
    m_catalog.refresh();
    m_refreshed = true;
}

bool MeshPicker::drawCombo(Guid& mesh)
{
    if (!m_refreshed)
    {
        refresh();
    }
    const CatalogMesh* const current = m_catalog.find(mesh);
    const std::string shown =
        !mesh.isValid() ? "None" : (current != nullptr ? current->name : toString(mesh));
    if (!ImGui::BeginCombo("##mesh", shown.c_str(), ImGuiComboFlags_HeightLargest))
    {
        return false;
    }
    bool chosen = false;
    if (ImGui::Selectable("None", !mesh.isValid()))
    {
        mesh = {};
        chosen = true;
    }
    if (const CatalogMesh* const other = drawChoices())
    {
        mesh = other->guid;
        chosen = true;
    }
    ImGui::EndCombo();
    return chosen;
}

const CatalogMesh* MeshPicker::drawChoices()
{
    if (ImGui::IsWindowAppearing())
    {
        refresh();
        m_filter[0] = '\0';
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(kChoicesWidth);
    ImGui::InputTextWithHint("##filter", "Search", m_filter.data(), m_filter.size());
    const CatalogMesh* chosen = nullptr;
    if (ImGui::BeginChild("Meshes", ImVec2(kChoicesWidth, kChoicesHeight)))
    {
        const CatalogMesh* before = nullptr;
        for (const CatalogMesh& mesh : m_catalog.meshes())
        {
            if (!containsIgnoringCase(mesh.name, m_filter.data()))
            {
                continue;
            }
            if (before == nullptr || before->model.guid != mesh.model.guid)
            {
                ImGui::SeparatorText(mesh.model.path.c_str());
            }
            before = &mesh;
            ImGui::PushID(&mesh);
            if (ImGui::Selectable(mesh.name.c_str()))
            {
                chosen = &mesh;
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopID();
        }
        if (before == nullptr)
        {
            ImGui::TextDisabled("No mesh");
        }
    }
    ImGui::EndChild();
    return chosen;
}

} // namespace kay::editor
