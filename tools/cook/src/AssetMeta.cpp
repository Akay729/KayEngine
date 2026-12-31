// SPDX-License-Identifier: MIT
#include "AssetMeta.h"

#include <format>
#include <utility>
#include <vector>

#include "kay/core/Log.h"
#include "kay/core/Types.h"
#include "kay/io/FileSystem.h"
#include "kay/io/Json.h"

namespace kay::cook
{
namespace
{

using assets::ColorSpace;
using assets::CookedKind;
using io::Json;
using io::JsonMember;

constexpr i64 kMetaVersion = 1;

[[nodiscard]] std::string_view toString(ColorSpace colorSpace)
{
    return colorSpace == ColorSpace::Srgb ? "srgb" : "linear";
}

// The settings that a kind of source has, with their values in `meta`.
[[nodiscard]] Json settingsToJson(const AssetMeta& meta, CookedKind kind)
{
    if (kind == CookedKind::Scene)
    {
        return Json::object(
            {{"levelsOfDetail", meta.meshes.levelsOfDetail}, {"closedParts", meta.meshes.closedParts}});
    }
    return Json::object({{"colorSpace", toString(meta.colorSpace)}});
}

// Reads one setting into `meta`; false when it does not exist for this kind of source, or its value makes no
// sense.
[[nodiscard]] bool readSetting(const JsonMember& setting, CookedKind kind, AssetMeta& meta)
{
    if (kind == CookedKind::Scene)
    {
        const std::optional<bool> value = setting.value.toBool();
        if (!value)
        {
            return false;
        }
        if (setting.name == "levelsOfDetail")
        {
            meta.meshes.levelsOfDetail = *value;
            return true;
        }
        if (setting.name == "closedParts")
        {
            meta.meshes.closedParts = *value;
            return true;
        }
        return false;
    }
    const std::string* const value = setting.value.string();
    if (setting.name != "colorSpace" || value == nullptr)
    {
        return false;
    }
    for (const ColorSpace colorSpace : {ColorSpace::Srgb, ColorSpace::Linear})
    {
        if (*value == toString(colorSpace))
        {
            meta.colorSpace = colorSpace;
            return true;
        }
    }
    return false;
}

[[nodiscard]] std::optional<AssetMeta> readMeta(const Json& json, const std::string& path, CookedKind kind)
{
    const Json* const version = json.find("version");
    const Json* const guidText = json.find("guid");
    if (version == nullptr || version->toInteger() != kMetaVersion)
    {
        logError("Cannot read {}: its \"version\" is not {}", path, kMetaVersion);
        return std::nullopt;
    }
    const std::optional<Guid> guid = guidText != nullptr && guidText->string() != nullptr
                                         ? guidFromText(*guidText->string())
                                         : std::nullopt;
    if (!guid)
    {
        logError("Cannot read {}: its \"guid\" is not made of 32 hexadecimal digits", path);
        return std::nullopt;
    }
    AssetMeta meta;
    meta.guid = *guid;
    if (const Json* const settings = json.find("import"))
    {
        for (const JsonMember& setting : settings->members())
        {
            if (!readSetting(setting, kind, meta))
            {
                logError("Cannot read {}: a {} has no setting \"{}\" with that value", path,
                         assets::toString(kind), setting.name);
                return std::nullopt;
            }
        }
    }
    return meta;
}

} // namespace

std::string metaPath(std::string_view source)
{
    return std::format("{}.meta", source);
}

std::optional<AssetMeta> loadOrCreateMeta(const io::FileSystem& files, std::string_view source,
                                          CookedKind kind)
{
    const std::string path = metaPath(source);
    if (files.info(path))
    {
        const std::optional<std::string> text = files.readText(path);
        const std::optional<Json> json = text ? Json::parse(*text, path) : std::nullopt;
        return json ? readMeta(*json, path, kind) : std::nullopt; // both have logged why
    }
    AssetMeta meta;
    meta.guid = createGuid();
    const Json json = Json::object({{"version", kMetaVersion},
                                    {"guid", kay::toString(meta.guid)},
                                    {"import", settingsToJson(meta, kind)}});
    const std::optional<std::string> text = json.toText();
    if (!text || !files.writeTextAtomic(path, *text))
    {
        return std::nullopt; // logged
    }
    logInfo("New asset: {}. Keep its .meta file with it in the repository", source);
    return meta;
}

void addTo(Hasher& hasher, const AssetMeta& meta)
{
    hasher.add(meta.guid.high);
    hasher.add(meta.guid.low);
    hasher.add(u32{meta.meshes.levelsOfDetail});
    hasher.add(u32{meta.meshes.closedParts});
    hasher.add(static_cast<u32>(meta.colorSpace));
}

} // namespace kay::cook
