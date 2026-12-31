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

using assets::CookedKind;
using io::Json;
using io::JsonMember;

constexpr i64 kMetaVersion = 1;

// The settings that a kind of source has, with their values in `meta`.
[[nodiscard]] Json settingsToJson(const AssetMeta& meta, CookedKind kind)
{
    std::vector<JsonMember> settings;
    if (kind == CookedKind::Scene)
    {
        settings = {{"levelsOfDetail", meta.meshes.levelsOfDetail}, {"closedParts", meta.meshes.closedParts}};
    }
    else
    {
        settings = {{"use", toString(meta.textures.use)}};
    }
    settings.push_back({"compressTextures", meta.textures.compress});
    settings.push_back({"textureReduction", meta.textures.reduction});
    return Json::object(std::move(settings));
}

[[nodiscard]] bool readBool(const Json& json, bool& value)
{
    const std::optional<bool> read = json.toBool();
    value = read.value_or(value);
    return read.has_value();
}

[[nodiscard]] bool readTransparentMaterials(const Json& json, std::vector<TransparentMaterial>& materials)
{
    for (const JsonMember& member : json.members())
    {
        const f64 alpha = member.value.toReal().value_or(-1.0);
        if (alpha < 0.0 || alpha > 1.0)
        {
            return false;
        }
        materials.push_back(TransparentMaterial{member.name, static_cast<f32>(alpha)});
    }
    return !materials.empty();
}

// Reads one setting into `meta`; false when it does not exist for this kind of source, or its value makes no
// sense.
[[nodiscard]] bool readSetting(const JsonMember& setting, CookedKind kind, AssetMeta& meta)
{
    if (setting.name == "compressTextures")
    {
        return readBool(setting.value, meta.textures.compress);
    }
    if (setting.name == "textureReduction")
    {
        const f64 value = setting.value.toReal().value_or(-1.0);
        meta.textures.reduction = static_cast<f32>(value);
        return value >= 0.0 && value <= f64{import::kMaxTextureReduction};
    }
    if (kind == CookedKind::Scene)
    {
        return (setting.name == "levelsOfDetail" && readBool(setting.value, meta.meshes.levelsOfDetail)) ||
               (setting.name == "closedParts" && readBool(setting.value, meta.meshes.closedParts)) ||
               (setting.name == "transparentMaterials" &&
                readTransparentMaterials(setting.value, meta.transparentMaterials));
    }
    const std::string* const text = setting.value.string();
    const std::optional<import::TextureUse> use =
        setting.name == "use" && text != nullptr ? import::textureUseFromText(*text) : std::nullopt;
    meta.textures.use = use.value_or(meta.textures.use);
    return use.has_value();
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
    addTo(hasher, meta.textures);
    for (const TransparentMaterial& material : meta.transparentMaterials)
    {
        hasher.add(material.name);
        hasher.add(material.alpha);
    }
}

void addTo(Hasher& hasher, const import::TextureOptions& options)
{
    hasher.add(static_cast<u32>(options.use));
    hasher.add(options.alphaCutoff);
    hasher.add(u32{options.compress});
    hasher.add(options.reduction);
}

} // namespace kay::cook
