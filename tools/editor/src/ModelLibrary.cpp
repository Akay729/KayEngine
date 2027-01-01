// SPDX-License-Identifier: MIT
#include "ModelLibrary.h"

#include <algorithm>
#include <utility>

#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedIndex.h"
#include "kay/core/Log.h"
#include "kay/core/Time.h"
#include "kay/game/ProbeSpheres.h"
#include "kay/rhi/Device.h"

namespace kay::editor
{

ModelLibrary::ModelLibrary(rhi::Device& device, const io::FileSystem& files, JobSystem& jobs,
                           std::string cookedFolder)
    : m_device(device), m_files(files), m_jobs(jobs), m_cookedFolder(std::move(cookedFolder))
{
    m_assets.emplace(m_device);
}

void ModelLibrary::clear()
{
    // GpuAssets never lets one asset go alone. What the frames in flight draw stays until they have ended.
    m_assets.emplace(m_device);
    m_models.clear();
    m_meshes.clear();
    m_givesLuminances = false;
    m_probeSphere.reset();
    m_mirrorSphere.reset();
    ++m_generation;
}

void ModelLibrary::load(const scene::Level& level, u32 maxImageSize)
{
    const std::optional<assets::CookedIndex> index = assets::CookedIndex::load(m_files, m_cookedFolder);
    const auto keyOf = [&index](const Guid& guid)
    {
        if (!index)
        {
            return Hash128{};
        }
        const auto source = std::ranges::find(index->sources(), guid, &assets::CookedSource::guid);
        return source != index->sources().end() ? source->key : Hash128{};
    };
    const auto isHere = [this](const scene::LevelModel& model)
    {
        return std::ranges::find(m_models, model.guid, &Model::guid) != m_models.end();
    };
    const bool madeAgain =
        std::ranges::any_of(m_models, [&](const Model& model) { return keyOf(model.guid) != model.key; });
    if (!m_models.empty() && (madeAgain || std::ranges::none_of(level.models, isHere)))
    {
        clear();
    }
    for (const scene::LevelModel& model : level.models)
    {
        if (!isHere(model))
        {
            loadModel(model, keyOf(model.guid), maxImageSize);
        }
    }
    m_device.flushUploads();
}

void ModelLibrary::loadModel(const scene::LevelModel& source, const Hash128& key, u32 maxImageSize)
{
    const Stopwatch stopwatch;
    const auto index = static_cast<u32>(m_models.size());
    Model& model = m_models.emplace_back();
    model.guid = source.guid;
    model.path = source.path;
    model.key = key;
    ++m_generation;

    std::optional<assets::CookedScene> cooked = assets::openCookedScene(m_files, m_cookedFolder, source.guid);
    if (!cooked)
    {
        logError("The model '{}' is not there: has kay-cook made it?", source.path);
        return;
    }
    std::vector<Guid> meshes = cooked->meshes;
    const std::optional<assets::SceneAsset> asset = assets::loadCookedParts(
        m_files, m_cookedFolder, std::move(*cooked), source.path, &m_jobs, maxImageSize);
    if (!asset)
    {
        return; // already logged why
    }
    const std::optional<u32> firstMesh = m_assets->addAsset(*asset);
    if (!firstMesh)
    {
        return; // already logged why
    }
    for (usize i = 0; i < meshes.size(); ++i)
    {
        LibraryMesh mesh;
        mesh.name = asset->meshes[i].name;
        mesh.number = *firstMesh + static_cast<u32>(i);
        mesh.bounds = asset->meshes[i].bounds;
        mesh.model = index;
        m_meshes.try_emplace(meshes[i], std::move(mesh));
    }
    model.meshes = std::move(meshes);
    m_givesLuminances =
        m_givesLuminances || std::ranges::any_of(asset->materials, [](const assets::Material& material)
                                                 { return material.emissiveStrength != 1.0f; });
    logInfo("Model '{}' loaded in {:.0f} ms: {} meshes, {} images", source.path,
            stopwatch.elapsedMilliseconds(), asset->meshes.size(), asset->images.size());
}

std::optional<u32> ModelLibrary::probeSphere()
{
    if (!m_probeSphere)
    {
        m_probeSphere = m_assets->addAsset(game::makeProbeSphere());
    }
    return m_probeSphere;
}

std::optional<u32> ModelLibrary::mirrorSphere()
{
    if (!m_mirrorSphere)
    {
        m_mirrorSphere = m_assets->addAsset(game::makeMirrorSphere());
    }
    return m_mirrorSphere;
}

const LibraryMesh* ModelLibrary::find(const Guid& mesh) const
{
    const auto found = m_meshes.find(mesh);
    return found == m_meshes.end() ? nullptr : &found->second;
}

} // namespace kay::editor
