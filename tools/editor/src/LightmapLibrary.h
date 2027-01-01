// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <string_view>
#include <unordered_map>

#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/game/LevelLight.h"

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::rhi
{
class Device;
} // namespace kay::rhi

namespace kay::editor
{

// The light of a level, lightmaps and probes, as kay-cook has made it, and the objects that have a lightmap.
// The level that is open may have changed since: an object that has moved keeps the light of where it was,
// and one that has another mesh goes without, because its texels are those of the mesh that it had: it gets
// the light of the probes, like those that have been added.
class LightmapLibrary
{
public:
    // `cookedFolder` is the one of the cooked files: "content:/.cooked". All must outlive the library.
    LightmapLibrary(rhi::Device& device, const io::FileSystem& files, std::string cookedFolder);

    // Those of the level at `path` in the content folder, such as "levels/room.level.json", in place of the
    // ones that are here, and waits for them. None for a level that has never been through kay-bake or
    // kay-cook, for an empty path, and, after logging why, when they cannot be read. Not between
    // Device::beginFrame and endFrame.
    void load(std::string_view path);

    // Who the node is among the lightmaps (scene::MeshInstance::lightmap), when it has this mesh; 0 when it
    // has none.
    [[nodiscard]] u32 find(u32 node, const Guid& mesh) const;
    [[nodiscard]] const game::LevelLight& light() const { return m_light; }
    [[nodiscard]] u32 objectCount() const { return static_cast<u32>(m_meshes.size()); }
    [[nodiscard]] u32 pageCount() const { return m_pageCount; }
    // Another number each time that they change.
    [[nodiscard]] u32 generation() const { return m_generation; }

private:
    // False, after logging why, when the files are there and cannot be read.
    [[nodiscard]] bool open(std::string_view path);

    const io::FileSystem& m_files;
    std::string m_cookedFolder;
    game::LevelLight m_light;
    std::unordered_map<u32, Guid> m_meshes; // of the nodes that have a lightmap, by id
    u32 m_pageCount = 0;
    u32 m_generation = 0;
};

} // namespace kay::editor
