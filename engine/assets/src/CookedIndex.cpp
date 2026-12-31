// SPDX-License-Identifier: MIT
#include "kay/assets/CookedIndex.h"

#include <algorithm>
#include <format>
#include <utility>

#include "kay/core/Log.h"
#include "kay/io/FileSystem.h"
#include "kay/io/Json.h"

namespace kay::assets
{
namespace
{

using io::Json;

constexpr i64 kIndexVersion = 1;

// The text of the member `name` of `object`; empty when it is not there or is something else.
[[nodiscard]] std::string_view textOf(const Json& object, std::string_view name)
{
    const Json* const value = object.find(name);
    const std::string* const text = value != nullptr ? value->string() : nullptr;
    return text != nullptr ? std::string_view(*text) : std::string_view();
}

[[nodiscard]] std::span<const Json> elementsOf(const Json& object, std::string_view name)
{
    const Json* const value = object.find(name);
    return value != nullptr ? value->elements() : std::span<const Json>();
}

[[nodiscard]] std::optional<CookedFileEntry> readFileEntry(const Json& json)
{
    const std::optional<Guid> guid = guidFromText(textOf(json, "guid"));
    const std::optional<CookedKind> kind = cookedKindFromText(textOf(json, "kind"));
    const Json* const bytes = json.find("bytes");
    const std::optional<i64> size = bytes != nullptr ? bytes->toInteger() : std::nullopt;
    if (!guid || !kind || !size || *size < 0)
    {
        return std::nullopt;
    }
    return CookedFileEntry{*guid, *kind, static_cast<u64>(*size)};
}

[[nodiscard]] std::optional<CookedSource> readSource(const Json& json)
{
    CookedSource source;
    source.path = textOf(json, "path");
    const std::optional<Guid> guid = guidFromText(textOf(json, "guid"));
    const std::optional<CookedKind> kind = cookedKindFromText(textOf(json, "kind"));
    const std::optional<Hash128> key = hash128FromText(textOf(json, "key"));
    if (source.path.empty() || !guid || !kind || !key)
    {
        return std::nullopt;
    }
    source.guid = *guid;
    source.kind = *kind;
    source.key = *key;
    for (const Json& dependency : elementsOf(json, "dependencies"))
    {
        const std::string* const path = dependency.string();
        if (path == nullptr)
        {
            return std::nullopt;
        }
        source.dependencies.push_back(*path);
    }
    for (const Json& file : elementsOf(json, "files"))
    {
        const std::optional<CookedFileEntry> entry = readFileEntry(file);
        if (!entry)
        {
            return std::nullopt;
        }
        source.files.push_back(*entry);
    }
    return source;
}

} // namespace

std::optional<CookedIndex> CookedIndex::load(const io::FileSystem& files, std::string_view folder)
{
    const std::string path = std::format("{}/{}", folder, kCookedIndexName);
    if (!files.info(path))
    {
        return std::nullopt;
    }
    const std::optional<std::string> text = files.readText(path);
    if (!text)
    {
        return std::nullopt; // readText has logged why
    }
    const std::optional<Json> json = Json::parse(*text, path);
    if (!json)
    {
        return std::nullopt; // parse has logged why
    }
    return fromJson(*json, path);
}

std::optional<CookedIndex> CookedIndex::fromJson(const Json& json, std::string_view name)
{
    const Json* const version = json.find("version");
    if (version == nullptr || version->toInteger() != kIndexVersion)
    {
        logError(
            "Cannot read {}: it is not an index of the version this engine reads. kay-cook makes it again",
            name);
        return std::nullopt;
    }
    std::vector<CookedSource> sources;
    for (const Json& element : elementsOf(json, "sources"))
    {
        std::optional<CookedSource> source = readSource(element);
        if (!source)
        {
            logError("Cannot read {}: source number {} is not written as it should. kay-cook makes it again",
                     name, sources.size() + 1);
            return std::nullopt;
        }
        sources.push_back(std::move(*source));
    }
    CookedIndex index;
    index.setSources(std::move(sources));
    return index;
}

io::Json CookedIndex::toJson() const
{
    Json sources = Json::array();
    for (const CookedSource& source : m_sources)
    {
        Json dependencies = Json::array();
        for (const std::string& dependency : source.dependencies)
        {
            dependencies.append(dependency);
        }
        Json files = Json::array();
        for (const CookedFileEntry& file : source.files)
        {
            files.append(Json::object(
                {{"guid", toString(file.guid)}, {"kind", toString(file.kind)}, {"bytes", file.bytes}}));
        }
        sources.append(Json::object({{"path", source.path},
                                     {"guid", toString(source.guid)},
                                     {"kind", toString(source.kind)},
                                     {"key", toString(source.key)},
                                     {"dependencies", std::move(dependencies)},
                                     {"files", std::move(files)}}));
    }
    return Json::object({{"version", kIndexVersion}, {"sources", std::move(sources)}});
}

const CookedSource* CookedIndex::find(std::string_view path) const
{
    const auto found = std::ranges::lower_bound(m_sources, path, {}, &CookedSource::path);
    return found != m_sources.end() && found->path == path ? &*found : nullptr;
}

void CookedIndex::setSources(std::vector<CookedSource> sources)
{
    std::ranges::sort(sources, {}, &CookedSource::path);
    m_sources = std::move(sources);
}

} // namespace kay::assets
