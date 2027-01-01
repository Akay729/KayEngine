// SPDX-License-Identifier: MIT
#include "kay/import/LightmapFile.h"

#include <algorithm>
#include <array>
#include <format>
#include <span>
#include <utility>

#include "kay/assets/Image.h"
#include "kay/assets/Ktx2.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/core/Reflection.h"
#include "kay/import/CookedWriter.h"
#include "kay/io/Json.h"
#include "kay/io/Package.h"
#include "kay/io/PackageWriter.h"
#include "kay/io/Serialize.h"
#include "kay/scene/Level.h"

namespace kay::import
{

// The table of the file, as its JSON has it.
struct LightmapFilePage
{
    u32 width = 0;
    u32 height = 0;
};
KAY_DESCRIBED(LightmapFilePage);

struct LightmapFilePlace
{
    u32 node = 0;
    u32 page = 0;
    u32 x = 0;
    u32 y = 0;
    u32 width = 0;
    u32 height = 0;
    std::string layout;
};
KAY_DESCRIBED(LightmapFilePlace);

struct LightmapFileTable
{
    std::string key;
    std::vector<LightmapFilePage> pages;
    std::vector<LightmapFilePlace> places;
};
KAY_DESCRIBED(LightmapFileTable);

KAY_REFLECT(LightmapFilePage, "import.LightmapPage", 1, KAY_FIELD(width, .unit = "texel"),
            KAY_FIELD(height, .unit = "texel"))

KAY_REFLECT(LightmapFilePlace, "import.LightmapPlace", 1,
            KAY_FIELD(node, .description = "The object, by its id in the level"),
            KAY_FIELD(page, .description = "The page, from 0"), KAY_FIELD(x, .unit = "texel"),
            KAY_FIELD(y, .unit = "texel"), KAY_FIELD(width, .unit = "texel"),
            KAY_FIELD(height, .unit = "texel"),
            KAY_FIELD(layout, .description = "The hash of the layout that its mesh had"))

KAY_REFLECT(LightmapFileTable, "import.Lightmaps", 1,
            KAY_FIELD(key, .description = "The hash of what the light was computed from"), KAY_FIELD(pages),
            KAY_FIELD(places))

namespace
{

constexpr std::string_view kTableName = "table.json";
constexpr std::string_view kProbesName = "probes.klightprobes";
constexpr std::string_view kReflectionsName = "reflections.kreflections";

[[nodiscard]] std::string lightName(usize page)
{
    return std::format("page{}.light.ktx2", page);
}

[[nodiscard]] std::string directionName(usize page)
{
    return std::format("page{}.direction.ktx2", page);
}

[[nodiscard]] std::string reflectionName(usize probe)
{
    return std::format("reflection{}.ktx2", probe);
}

// What is at the corner of a triangle, as the hash takes it.
struct Corner
{
    std::array<f32, 3> position{};
    std::array<u16, 2> uv{};

    [[nodiscard]] auto operator<=>(const Corner& other) const = default;
};
static_assert(sizeof(Corner) == 16, "Corner must have no padding: its bytes are hashed");

// What is wrong in the file at `path`, and what to do about it.
std::nullopt_t damaged(const std::filesystem::path& path, std::string_view what)
{
    logError("Cannot read the lightmaps in {}: {}. kay-bake computes them again", toUtf8String(path), what);
    return std::nullopt;
}

[[nodiscard]] std::optional<std::vector<std::byte>> readWhole(const io::Package& package,
                                                              std::string_view name)
{
    const io::Package::File* const file = package.find(name);
    return file != nullptr ? package.read(*file, 0, static_cast<usize>(file->size)) : std::nullopt;
}

[[nodiscard]] std::optional<LightmapFileTable> readTable(const io::Package& package,
                                                         const std::filesystem::path& path)
{
    const std::optional<std::vector<std::byte>> bytes = readWhole(package, kTableName);
    if (!bytes)
    {
        return damaged(path, "it has no table");
    }
    const std::string name = toUtf8String(path);
    const std::optional<io::Json> json =
        io::Json::parse({reinterpret_cast<const char*>(bytes->data()), bytes->size()}, name);
    return json ? io::fromJson<LightmapFileTable>(*json, name) : std::nullopt; // both have logged why
}

// Whether `file` is an image of `page` in this format, which fills it.
[[nodiscard]] bool isImageOf(const LightmapFilePage& page, std::span<const std::byte> file,
                             assets::PixelFormat format, std::string_view name)
{
    const std::optional<assets::Image> image = assets::readKtx2(file, name);
    return image && image->format == format && image->colorSpace == assets::ColorSpace::Linear &&
           image->width == page.width && image->height == page.height && image->levels.size() == 1;
}

// Whether `file` is the image of `probe`.
[[nodiscard]] bool isImageOf(const assets::ReflectionProbe& probe, std::span<const std::byte> file,
                             std::string_view name)
{
    const std::optional<assets::Image> image = assets::readKtx2(file, name);
    return image && image->format == assets::PixelFormat::Bc6h &&
           image->colorSpace == assets::ColorSpace::Linear && image->width == probe.side &&
           image->height == probe.side * 6 &&
           image->levels.size() == assets::reflectionLevelCount(probe.side);
}

// The probes of the file and their images; nullopt, after logging why, when something is missing. Those of a
// file without any are none.
[[nodiscard]] std::optional<std::vector<BakedReflection>> readReflections(const io::Package& package,
                                                                          const std::filesystem::path& path)
{
    std::vector<BakedReflection> reflections;
    if (package.find(kReflectionsName) == nullptr)
    {
        return reflections;
    }
    const std::optional<std::vector<std::byte>> bytes = readWhole(package, kReflectionsName);
    const std::optional<assets::ReflectionProbes> probes =
        bytes ? assets::readCookedReflections(*bytes, kReflectionsName) : std::nullopt;
    if (!probes)
    {
        return damaged(path, "its reflection probes cannot be read");
    }
    for (usize i = 0; i < probes->probes.size(); ++i)
    {
        std::optional<std::vector<std::byte>> image = readWhole(package, reflectionName(i));
        if (!image || !isImageOf(probes->probes[i], *image, reflectionName(i)))
        {
            return damaged(path, std::format("the image of the reflection probe {} is not there", i));
        }
        reflections.push_back({probes->probes[i], std::move(*image)});
    }
    return reflections;
}

} // namespace

std::string lightmapFilePath(std::string_view level)
{
    KAY_ASSERT_MSG(level.ends_with(scene::kLevelFileSuffix), "{} is not a level", level);
    level.remove_suffix(scene::kLevelFileSuffix.size());
    return std::format("{}{}", level, kLightmapFileSuffix);
}

Hash128 lightmapLayoutHash(const assets::SceneMesh& mesh)
{
    KAY_PROFILE_ZONE("Hash lightmap layout");
    const assets::LightmapLayout& layout = mesh.lightmap;
    Hash128 sum; // of those of the triangles: the same in any order
    for (const assets::MeshPart& part : mesh.parts)
    {
        for (u32 first = part.firstIndex; !layout.isEmpty() && first < part.firstIndex + part.indexCount;
             first += 3)
        {
            std::array<Corner, 3> corners;
            for (u32 i = 0; i < 3; ++i)
            {
                const u32 vertex = mesh.indices[first + i];
                corners[i] = {mesh.vertices[vertex].position, layout.uvs[vertex]};
            }
            std::ranges::sort(corners, [](const Corner& a, const Corner& b) { return a < b; });
            const Hash128 hash = hash128(std::as_bytes(std::span(corners)));
            sum.high += hash.high;
            sum.low += hash.low;
        }
    }
    Hasher hasher;
    hasher.add("lightmap layout");
    hasher.add(layout.width);
    hasher.add(layout.height);
    hasher.add(sum);
    return hasher.finish();
}

bool writeLightmapFile(const std::filesystem::path& path, const BakedLightmaps& lightmaps, JobSystem& jobs)
{
    KAY_PROFILE_ZONE("Write lightmap file");
    LightmapFileTable table;
    table.key = toString(lightmaps.key);
    for (const BakedPage& page : lightmaps.pages)
    {
        table.pages.push_back({page.width, page.height});
    }
    for (const BakedPlace& baked : lightmaps.places)
    {
        const assets::LightmapPlace& place = baked.place;
        table.places.push_back(
            {place.node, place.page, place.x, place.y, place.width, place.height, toString(baked.layout)});
    }
    const std::optional<std::string> text = io::toJson(table).toText();
    std::optional<io::PackageWriter> package = io::PackageWriter::create(path, jobs);
    if (!text || !package || !package->add(kTableName, std::as_bytes(std::span(*text))))
    {
        return false; // all of them have logged why
    }
    for (usize i = 0; i < lightmaps.pages.size(); ++i)
    {
        if (!package->add(lightName(i), lightmaps.pages[i].light) ||
            !package->add(directionName(i), lightmaps.pages[i].direction))
        {
            return false; // logged
        }
    }
    assets::ReflectionProbes reflections;
    for (usize i = 0; i < lightmaps.reflections.size(); ++i)
    {
        reflections.probes.push_back(lightmaps.reflections[i].probe);
        if (!package->add(reflectionName(i), lightmaps.reflections[i].image))
        {
            return false; // logged
        }
    }
    return package->add(kProbesName, writeCookedLightProbes(lightmaps.probes, lightmaps.key)) &&
           package->add(kReflectionsName, writeCookedReflections(reflections, lightmaps.key)) &&
           package->finish();
}

std::optional<BakedLightmaps> readLightmapFile(const std::filesystem::path& path)
{
    KAY_PROFILE_ZONE("Read lightmap file");
    const std::optional<io::Package> package = io::Package::open(path);
    const std::optional<LightmapFileTable> table = package ? readTable(*package, path) : std::nullopt;
    if (!table)
    {
        return std::nullopt; // logged
    }
    BakedLightmaps lightmaps;
    const std::optional<Hash128> key = hash128FromText(table->key);
    if (!key)
    {
        return damaged(path, "it does not say what it was computed from");
    }
    lightmaps.key = *key;
    for (usize i = 0; i < table->pages.size(); ++i)
    {
        const LightmapFilePage& page = table->pages[i];
        std::optional<std::vector<std::byte>> light = readWhole(*package, lightName(i));
        std::optional<std::vector<std::byte>> direction = readWhole(*package, directionName(i));
        if (!light || !direction || !isImageOf(page, *light, assets::PixelFormat::Bc6h, lightName(i)) ||
            !isImageOf(page, *direction, assets::PixelFormat::Bc7, directionName(i)))
        {
            return damaged(path, std::format("the images of page {} are not those of its table", i));
        }
        lightmaps.pages.push_back({page.width, page.height, std::move(*light), std::move(*direction)});
    }
    for (const LightmapFilePlace& place : table->places)
    {
        const std::optional<Hash128> layout = hash128FromText(place.layout);
        if (!layout)
        {
            return damaged(path, std::format("it does not say which mesh the object {} had", place.node));
        }
        lightmaps.places.push_back(
            {{place.node, place.page, place.x, place.y, place.width, place.height}, *layout});
    }
    assets::Lightmaps check;
    for (const BakedPage& page : lightmaps.pages)
    {
        check.pages.push_back({page.width, page.height, {}, {}});
    }
    for (const BakedPlace& place : lightmaps.places)
    {
        check.places.push_back(place.place);
    }
    if (const std::string problem = assets::findProblem(check); !problem.empty())
    {
        return damaged(path, problem);
    }
    if (package->find(kProbesName) != nullptr)
    {
        const std::optional<std::vector<std::byte>> bytes = readWhole(*package, kProbesName);
        std::optional<assets::LightProbes> probes =
            bytes ? assets::readCookedLightProbes(*bytes, kProbesName) : std::nullopt;
        if (!probes)
        {
            return damaged(path, "its light probes cannot be read");
        }
        lightmaps.probes = std::move(*probes);
    }
    std::optional<std::vector<BakedReflection>> reflections = readReflections(*package, path);
    if (!reflections)
    {
        return std::nullopt; // logged
    }
    lightmaps.reflections = std::move(*reflections);
    return lightmaps;
}

std::optional<Hash128> readLightmapFileKey(const std::filesystem::path& path)
{
    const std::optional<io::Package> package = io::Package::open(path);
    const std::optional<LightmapFileTable> table = package ? readTable(*package, path) : std::nullopt;
    return table ? hash128FromText(table->key) : std::nullopt;
}

} // namespace kay::import
