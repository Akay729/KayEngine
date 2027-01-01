// SPDX-License-Identifier: MIT
#include "kay/assets/Lightmaps.h"

#include <algorithm>
#include <format>
#include <string>

#include "kay/assets/CookedFile.h"
#include "kay/assets/CookedRecords.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/io/FileSystem.h"

namespace kay::assets
{
namespace
{

constexpr u32 kBlockSide = 4; // of the compressed formats

[[nodiscard]] bool isSide(u32 texels)
{
    return texels > 0 && texels <= kMaxLightmapSide && texels % kBlockSide == 0;
}

[[nodiscard]] bool isInside(const LightmapPlace& place, const LightmapPage& page)
{
    return place.width > 0 && place.height > 0 && place.x <= page.width && place.y <= page.height &&
           place.width <= page.width - place.x && place.height <= page.height - place.y;
}

} // namespace

const LightmapPlace* Lightmaps::find(u32 node) const
{
    const auto found = std::ranges::lower_bound(places, node, {}, &LightmapPlace::node);
    return found != places.end() && found->node == node ? &*found : nullptr;
}

std::string findProblem(const Lightmaps& lightmaps)
{
    for (usize i = 0; i < lightmaps.pages.size(); ++i)
    {
        const LightmapPage& page = lightmaps.pages[i];
        if (!isSide(page.width) || !isSide(page.height))
        {
            return std::format("page {} is {}x{}", i, page.width, page.height);
        }
    }
    for (usize i = 0; i < lightmaps.places.size(); ++i)
    {
        const LightmapPlace& place = lightmaps.places[i];
        if (place.page >= lightmaps.pages.size() || !isInside(place, lightmaps.pages[place.page]))
        {
            return std::format("the object {} has its lightmap outside the pages", place.node);
        }
        if (i > 0 && lightmaps.places[i - 1].node >= place.node)
        {
            return std::format("the object {} is out of order", place.node);
        }
    }
    return {};
}

std::optional<Lightmaps> readCookedLightmaps(std::span<const std::byte> file, std::string_view name)
{
    const std::optional<CookedReader> reader = CookedReader::open(file, CookedKind::Lightmaps, name);
    if (!reader)
    {
        return std::nullopt; // logged
    }
    const auto pages = reader->records<CookedLightmapPage>(static_cast<u32>(CookedLightmapsSection::Pages));
    const auto places =
        reader->records<CookedLightmapPlace>(static_cast<u32>(CookedLightmapsSection::Places));
    Lightmaps lightmaps;
    for (const CookedLightmapPage& page : pages.value_or(std::vector<CookedLightmapPage>{}))
    {
        lightmaps.pages.push_back({page.width, page.height, page.light, page.direction});
    }
    for (const CookedLightmapPlace& place : places.value_or(std::vector<CookedLightmapPlace>{}))
    {
        lightmaps.places.push_back({place.node, place.page, place.x, place.y, place.width, place.height});
    }
    std::string problem = pages && places ? findProblem(lightmaps) : "its lightmaps are missing";
    if (!std::ranges::all_of(lightmaps.pages, [](const LightmapPage& page)
                             { return page.light.isValid() && page.direction.isValid(); }))
    {
        problem = "a page does not say which images it has";
    }
    if (!problem.empty())
    {
        logError("Cannot read {}: {}. kay-cook --force makes it again", name, problem);
        return std::nullopt;
    }
    return lightmaps;
}

std::optional<Lightmaps> openCookedLightmaps(const io::FileSystem& files, std::string_view folder,
                                             const Guid& level)
{
    KAY_PROFILE_ZONE("Open cooked lightmaps");
    const std::string path =
        std::format("{}/{}", folder, cookedFileName(cookedLightmapsGuid(level), CookedKind::Lightmaps));
    if (!files.info(path))
    {
        return Lightmaps{}; // nobody has run kay-bake for it
    }
    const std::optional<std::vector<std::byte>> file = files.readFile(path);
    return file ? readCookedLightmaps(*file, path) : std::nullopt; // both have logged why
}

} // namespace kay::assets
