// SPDX-License-Identifier: MIT
#include "LightmapLibrary.h"

#include <optional>
#include <utility>

#include "kay/assets/CookedIndex.h"
#include "kay/assets/Lightmaps.h"
#include "kay/game/LevelLightmaps.h"
#include "kay/scene/Level.h"

namespace kay::editor
{

LightmapLibrary::LightmapLibrary(rhi::Device& device, const io::FileSystem& files, std::string cookedFolder)
    : m_files(files), m_cookedFolder(std::move(cookedFolder)), m_lightmaps(device)
{
}

void LightmapLibrary::load(std::string_view path)
{
    m_meshes.clear();
    m_pageCount = 0;
    ++m_generation;
    if (path.empty() || !open(path))
    {
        m_meshes.clear();
        m_pageCount = 0;
        m_lightmaps.begin({});
        m_lightmaps.waitForUploads();
    }
}

bool LightmapLibrary::open(std::string_view path)
{
    const std::optional<assets::CookedIndex> index = assets::CookedIndex::load(m_files, m_cookedFolder);
    const assets::CookedSource* const source = index ? index->find(path) : nullptr;
    if (source == nullptr || source->kind != assets::CookedKind::Level)
    {
        return false; // kay-cook has never seen it
    }
    const std::optional<assets::Lightmaps> lightmaps =
        assets::openCookedLightmaps(m_files, m_cookedFolder, source->guid);
    if (!lightmaps || lightmaps->isEmpty())
    {
        return false; // already logged why, when there should be some
    }
    // The level as it was when they were put in the game.
    const std::optional<scene::Level> level = scene::openCookedLevel(m_files, m_cookedFolder, source->guid);
    if (!level || !game::loadLightmaps(m_files, m_cookedFolder, source->guid, m_lightmaps))
    {
        return false; // already logged why
    }
    for (const assets::LightmapPlace& place : lightmaps->places)
    {
        if (const std::optional<usize> node = scene::findNode(*level, place.node))
        {
            m_meshes.emplace(place.node, level->nodes[*node].mesh);
        }
    }
    m_pageCount = static_cast<u32>(lightmaps->pages.size());
    return true;
}

u32 LightmapLibrary::find(u32 node, const Guid& mesh) const
{
    const auto found = m_meshes.find(node);
    return found != m_meshes.end() && found->second == mesh ? node : 0;
}

} // namespace kay::editor
