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
// Of an object that moves, in kilograms: a cup and a lorry. Outside of them it is a mistake.
constexpr f64 kMinMass = 0.01;
constexpr f64 kMaxMass = 50'000.0;

// The settings that a kind of source has, with their values in `meta`.
[[nodiscard]] Json settingsToJson(const AssetMeta& meta, CookedKind kind)
{
    std::vector<JsonMember> settings;
    if (kind == CookedKind::Level)
    {
        return Json::object(); // all there is to say of a level is in it
    }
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

// Reads an object of names, each with a number from `min` to `max`, as a list of T; false for anything else,
// and for an empty one.
template <typename T>
[[nodiscard]] bool readNumbers(const Json& json, f64 min, f64 max, std::vector<T>& list)
{
    for (const JsonMember& member : json.members())
    {
        const std::optional<f64> number = member.value.toReal();
        if (!number || *number < min || *number > max)
        {
            return false;
        }
        list.push_back(T{member.name, static_cast<f32>(*number)});
    }
    return !list.empty();
}

// The same, where each name has a text, which is not empty.
template <typename T>
[[nodiscard]] bool readTexts(const Json& json, std::vector<T>& list)
{
    for (const JsonMember& member : json.members())
    {
        const std::string* const text = member.value.string();
        if (text == nullptr || text->empty())
        {
            return false;
        }
        list.push_back(T{member.name, *text});
    }
    return !list.empty();
}

// Reads one setting into `meta`; false when it does not exist for this kind of source, or its value makes no
// sense.
[[nodiscard]] bool readSetting(const JsonMember& setting, CookedKind kind, AssetMeta& meta)
{
    if (kind == CookedKind::Level)
    {
        return false;
    }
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
                readNumbers(setting.value, 0.0, 1.0, meta.transparentMaterials)) ||
               (setting.name == "movableObjects" &&
                readNumbers(setting.value, kMinMass, kMaxMass, meta.movableObjects)) ||
               (setting.name == "attachedObjects" && readTexts(setting.value, meta.attachedObjects)) ||
               (setting.name == "surfaces" && readTexts(setting.value, meta.surfaces));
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
    hasher.add("movableObjects");
    for (const MovableObject& object : meta.movableObjects)
    {
        hasher.add(object.node);
        hasher.add(object.mass);
    }
    hasher.add("attachedObjects");
    for (const AttachedObject& object : meta.attachedObjects)
    {
        hasher.add(object.node);
        hasher.add(object.to);
    }
    hasher.add("surfaces");
    for (const MaterialSurface& surface : meta.surfaces)
    {
        hasher.add(surface.material);
        hasher.add(surface.surface);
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
