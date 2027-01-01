// SPDX-License-Identifier: MIT
#include "kay/game/LevelLightmaps.h"

#include <format>
#include <memory>
#include <optional>
#include <utility>

#include "kay/assets/CookedAssets.h"
#include "kay/assets/Image.h"
#include "kay/assets/Lightmaps.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/core/Types.h"
#include "kay/io/AsyncReader.h"
#include "kay/render/GpuLightmaps.h"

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

} // namespace

bool streamLightmaps(io::AsyncReader& reader, const io::FileSystem& files, std::string_view folder,
                     const Guid& level, render::GpuLightmaps& lightmaps)
{
    const std::optional<assets::Lightmaps> source = open(files, folder, level);
    if (!source)
    {
        return false;
    }
    const u32 loading = lightmaps.begin(*source);
    forEachImage(*source,
                 [&](u32 page, LightmapImage which, const Guid& guid)
                 {
                     assets::streamCookedImage(
                         reader, folder, guid, std::format("lightmap page {}", page),
                         [&lightmaps, loading, page, which](std::shared_ptr<const assets::SceneImage> image)
                         {
                             const assets::Image* const pixels = image != nullptr ? &image->image : nullptr;
                             lightmaps.setImage(
                                 loading, page, which,
                                 std::shared_ptr<const assets::Image>(std::move(image), pixels));
                         });
                 });
    return true;
}

bool loadLightmaps(const io::FileSystem& files, std::string_view folder, const Guid& level,
                   render::GpuLightmaps& lightmaps)
{
    KAY_PROFILE_ZONE("Load lightmaps");
    const std::optional<assets::Lightmaps> source = open(files, folder, level);
    if (!source)
    {
        return false;
    }
    const u32 loading = lightmaps.begin(*source);
    forEachImage(*source,
                 [&](u32 page, LightmapImage which, const Guid& guid)
                 {
                     std::optional<assets::Image> image = assets::loadCookedImage(files, folder, guid);
                     lightmaps.setImage(loading, page, which,
                                        image ? std::make_shared<const assets::Image>(std::move(*image))
                                              : nullptr);
                 });
    lightmaps.waitForUploads();
    return lightmaps.isEmpty() == source->isEmpty();
}

} // namespace kay::game
