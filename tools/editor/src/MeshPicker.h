// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <string>
#include <utility>
#include <vector>

#include "kay/core/Guid.h"
#include "kay/math/Bounds.h"
#include "kay/scene/Level.h"

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::editor
{

// A mesh that a level can place, and the model that it comes from.
struct CatalogMesh
{
    Guid guid;
    std::string name;
    math::Aabb bounds;
    scene::LevelModel model;
};

// The meshes of every model that kay-cook has made, those of the level or not.
class MeshCatalog
{
public:
    // `cookedFolder` is the one of the cooked files: "content:/.cooked". The files must outlive the catalog.
    MeshCatalog(const io::FileSystem& files, std::string cookedFolder);

    // Reads what there is now: kay-cook may have run. A model that cannot be read is a warning in the log.
    void refresh();
    // Those of a model one after the other, in the order of its file; the models in the order of their paths.
    [[nodiscard]] const std::vector<CatalogMesh>& meshes() const { return m_meshes; }
    // nullptr when there is none.
    [[nodiscard]] const CatalogMesh* find(const Guid& guid) const;

private:
    const io::FileSystem& m_files;
    std::string m_cookedFolder;
    std::vector<CatalogMesh> m_meshes;
};

// The widgets to choose a mesh from a catalog, which they refresh each time that they open.
class MeshPicker
{
public:
    explicit MeshPicker(MeshCatalog catalog) : m_catalog(std::move(catalog)) {}

    // A list that opens from a line with the name of `mesh`, with a field to look for one. True when the user
    // has chosen: another mesh, or none.
    [[nodiscard]] bool drawCombo(Guid& mesh);
    // What is inside the list, for a menu that is open. nullptr until the user chooses.
    [[nodiscard]] const CatalogMesh* drawChoices();

    [[nodiscard]] const MeshCatalog& catalog() const { return m_catalog; }

private:
    void refresh();

    MeshCatalog m_catalog;
    std::array<char, 128> m_filter{};
    bool m_refreshed = false; // at least once: the name in the line comes from there
};

} // namespace kay::editor
