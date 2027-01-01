// SPDX-License-Identifier: MIT
#include "kay/game/LevelLight.h"

#include <algorithm>
#include <format>
#include <memory>
#include <optional>
#include <utility>

#include "kay/assets/CookedAssets.h"
#include "kay/assets/Image.h"
#include "kay/assets/Lightmaps.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/io/AsyncReader.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"
#include "kay/scene/LevelProbes.h"

namespace kay::game
{
namespace
{

using render::LightmapImage;

// Calls `visit` with each image of `lightmaps`: the number of its page, which of the two it is, its Guid.
template <typename Visit>
void forEachImage(const assets::Lightmaps& lightmaps, const Visit& visit)
{
    for (u32 page = 0; page < lightmaps.pages.size(); ++page)
    {
        visit(page, LightmapImage::Light, lightmaps.pages[page].light);
        visit(page, LightmapImage::Direction, lightmaps.pages[page].direction);
    }
}

// nullopt after logging why.
[[nodiscard]] std::optional<assets::Lightmaps> open(const io::FileSystem& files, std::string_view folder,
                                                    const Guid& level)
{
    std::optional<assets::Lightmaps> lightmaps = assets::openCookedLightmaps(files, folder, level);
    if (lightmaps && !lightmaps->isEmpty())
    {
        logInfo("The level has lightmaps: {} objects in {} pages", lightmaps->places.size(),
                lightmaps->pages.size());
    }
    return lightmaps;
}

// nullopt after logging why: the level is the same without, only duller.
[[nodiscard]] std::optional<assets::ReflectionProbes>
openReflections(const io::FileSystem& files, std::string_view folder, const Guid& level)
{
    std::optional<assets::ReflectionProbes> reflections = assets::openCookedReflections(files, folder, level);
    if (reflections && !reflections->isEmpty())
    {
        logInfo("The level has {} reflection probes", reflections->probes.size());
    }
    return reflections;
}

[[nodiscard]] std::shared_ptr<const assets::LightProbes> noProbes()
{
    return std::make_shared<const assets::LightProbes>();
}

void logProbes(const assets::LightProbes& probes)
{
    if (!probes.isEmpty())
    {
        logInfo("The level has {} light probes in {} grids", probes.probes.size(), probes.grids.size());
    }
}

// The lightmaps light all of the instance: nothing of it needs the probes.
[[nodiscard]] bool isInLightmaps(const render::RenderInstance& instance, const render::GpuMesh& mesh,
                                 const render::GpuAssets& assets, const render::GpuLightmaps& lightmaps)
{
    return mesh.lightmapUvs && lightmaps.find(instance.lightmap) != 0 &&
           std::ranges::none_of(
               mesh.parts, [&assets](const render::GpuMeshPart& part)
               { return assets.materialInfo(part.material).alphaMode == assets::AlphaMode::Blend; });
}

} // namespace

LevelLight::LevelLight(rhi::Device& device) : m_lightmaps(device), m_reflections(device), m_probes(noProbes())
{
}

bool LevelLight::stream(io::AsyncReader& reader, const io::FileSystem& files, std::string_view folder,
                        const Guid& level)
{
    const std::optional<assets::Lightmaps> source = open(files, folder, level);
    if (!source)
    {
        return false;
    }
    const u32 loading = m_lightmaps.begin(*source);
    forEachImage(*source,
                 [&](u32 page, LightmapImage which, const Guid& guid)
                 {
                     assets::streamCookedImage(
                         reader, folder, guid, std::format("lightmap page {}", page),
                         [this, loading, page, which](std::shared_ptr<const assets::SceneImage> image)
                         {
                             const assets::Image* const pixels = image != nullptr ? &image->image : nullptr;
                             m_lightmaps.setImage(
                                 loading, page, which,
                                 std::shared_ptr<const assets::Image>(std::move(image), pixels));
                         });
                 });
    m_reflectionProbes = openReflections(files, folder, level).value_or(assets::ReflectionProbes{});
    const u32 reflectionsLoading = m_reflections.begin(m_reflectionProbes);
    for (u32 i = 0; i < m_reflectionProbes.probes.size(); ++i)
    {
        assets::streamCookedImage(
            reader, folder, m_reflectionProbes.probes[i].image, std::format("reflection probe {}", i),
            [this, reflectionsLoading, i](std::shared_ptr<const assets::SceneImage> image)
            {
                const assets::Image* const pixels = image != nullptr ? &image->image : nullptr;
                m_reflections.setImage(reflectionsLoading, i,
                                       std::shared_ptr<const assets::Image>(std::move(image), pixels));
            });
    }
    const u32 probesLoading = ++m_probesLoading;
    m_probesAreComing = assets::streamCookedLightProbes(
        reader, files, folder, level,
        [this, probesLoading](std::shared_ptr<const assets::LightProbes> probes)
        {
            if (probesLoading != m_probesLoading)
            {
                return; // others have been asked for since
            }
            m_probesAreComing = false;
            m_probes = probes != nullptr ? std::move(probes) : noProbes();
            logProbes(*m_probes);
        });
    if (!m_probesAreComing)
    {
        m_probes = noProbes();
    }
    return true;
}

bool LevelLight::load(const io::FileSystem& files, std::string_view folder, const Guid& level)
{
    KAY_PROFILE_ZONE("Load the light of a level");
    const std::optional<assets::Lightmaps> source = open(files, folder, level);
    if (!source)
    {
        return false;
    }
    const u32 loading = m_lightmaps.begin(*source);
    forEachImage(*source,
                 [&](u32 page, LightmapImage which, const Guid& guid)
                 {
                     std::optional<assets::Image> image = assets::loadCookedImage(files, folder, guid);
                     m_lightmaps.setImage(loading, page, which,
                                          image ? std::make_shared<const assets::Image>(std::move(*image))
                                                : nullptr);
                 });
    std::optional<assets::ReflectionProbes> reflections = openReflections(files, folder, level);
    const bool hasReflections = reflections.has_value();
    m_reflectionProbes = std::move(reflections).value_or(assets::ReflectionProbes{});
    const u32 reflectionsLoading = m_reflections.begin(m_reflectionProbes);
    for (u32 i = 0; i < m_reflectionProbes.probes.size(); ++i)
    {
        std::optional<assets::Image> image =
            assets::loadCookedImage(files, folder, m_reflectionProbes.probes[i].image);
        m_reflections.setImage(reflectionsLoading, i,
                               image ? std::make_shared<const assets::Image>(std::move(*image)) : nullptr);
    }
    m_lightmaps.waitForUploads();
    m_reflections.waitForUploads();
    std::optional<assets::LightProbes> probes = assets::openCookedLightProbes(files, folder, level);
    const bool complete = probes.has_value() && hasReflections &&
                          m_lightmaps.isEmpty() == source->isEmpty() &&
                          m_reflections.isEmpty() == m_reflectionProbes.isEmpty();
    ++m_probesLoading;
    m_probesAreComing = false;
    m_probes = probes ? std::make_shared<const assets::LightProbes>(std::move(*probes)) : noProbes();
    logProbes(*m_probes);
    return complete;
}

void LevelLight::clear()
{
    m_lightmaps.begin({});
    m_reflections.begin({});
    m_reflectionProbes = {};
    m_lightmaps.waitForUploads();
    m_reflections.waitForUploads();
    ++m_probesLoading;
    m_probesAreComing = false;
    m_probes = noProbes();
}

u32 lightInstances(render::RenderView& view, const render::GpuAssets& assets,
                   const render::GpuLightmaps& lightmaps, const assets::LightProbes& probes)
{
    KAY_PROFILE_ZONE("Light from the probes");
    if (probes.isEmpty() || lightmaps.isEmpty())
    {
        return 0;
    }
    u32 lit = 0;
    for (render::RenderInstance& instance : view.instances)
    {
        if (instance.shadowOnly || instance.mesh >= assets.meshCount())
        {
            continue;
        }
        const render::GpuMesh& mesh = assets.mesh(instance.mesh);
        // A mesh without parts is still on its way.
        if (mesh.parts.empty() || mesh.bounds.isEmpty() || isInLightmaps(instance, mesh, assets, lightmaps))
        {
            continue;
        }
        const math::Vec3 center(instance.world * math::Vec4(mesh.bounds.center(), 1.0f));
        if (const std::optional<math::SphericalHarmonics> light = scene::probeLight(probes, center))
        {
            view.ambientLights.push_back(*light);
            instance.ambientLight = static_cast<u32>(view.ambientLights.size());
            ++lit;
        }
    }
    return lit;
}

} // namespace kay::game
