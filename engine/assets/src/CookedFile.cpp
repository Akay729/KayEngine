// SPDX-License-Identifier: MIT
#include "kay/assets/CookedFile.h"

#include <algorithm>
#include <bit>
#include <format>
#include <iterator>

#include "kay/assets/Ktx2.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"

namespace kay::assets
{

static_assert(std::endian::native == std::endian::little, "cooked files are little-endian");

namespace
{

// Reads the start of the header, which is the same in every version; nullopt when `file` is too short for it
// or is something else.
[[nodiscard]] std::optional<CookedHeader> readHeader(std::span<const std::byte> file)
{
    CookedHeader header;
    if (file.size() < sizeof(header))
    {
        return std::nullopt;
    }
    std::memcpy(&header, file.data(), sizeof(header));
    if (header.magic != kCookedMagic)
    {
        return std::nullopt;
    }
    return header;
}

} // namespace

std::string_view toString(CookedKind kind)
{
    switch (kind)
    {
        case CookedKind::Scene:
            return "scene";
        case CookedKind::Mesh:
            return "mesh";
        case CookedKind::Image:
            return "image";
        case CookedKind::Collision:
            return "collision";
        case CookedKind::Level:
            return "level";
        case CookedKind::Lightmaps:
            return "lightmaps";
        case CookedKind::LightProbes:
            return "lightprobes";
        case CookedKind::Reflections:
            return "reflections";
    }
    return "unknown";
}

std::optional<CookedKind> cookedKindFromText(std::string_view text)
{
    for (const CookedKind kind : kCookedKinds)
    {
        if (text == toString(kind))
        {
            return kind;
        }
    }
    return std::nullopt;
}

std::string cookedFileName(const Guid& guid, CookedKind kind)
{
    return std::format("{}.{}", toString(guid),
                       kind == CookedKind::Image ? "ktx2" : std::format("k{}", toString(kind)));
}

Guid cookedCollisionGuid(const Guid& mesh)
{
    return derivedGuid(mesh, "collision", "");
}

Guid cookedLightmapsGuid(const Guid& level)
{
    return derivedGuid(level, "lightmaps", "");
}

Guid cookedLightProbesGuid(const Guid& level)
{
    return derivedGuid(level, "lightprobes", "");
}

Guid cookedReflectionsGuid(const Guid& level)
{
    return derivedGuid(level, "reflections", "");
}

u32 cookedVersion(CookedKind kind)
{
    switch (kind)
    {
        case CookedKind::Scene:
            return 4;
        case CookedKind::Mesh:
            return 3;
        case CookedKind::Image:
            return 2;
        case CookedKind::Collision:
        case CookedKind::Level:
        case CookedKind::Lightmaps:
        case CookedKind::LightProbes:
        case CookedKind::Reflections:
            return 1;
    }
    return 0;
}

std::optional<CookedReader> CookedReader::open(std::span<const std::byte> file, CookedKind kind,
                                               std::string_view name)
{
    const auto refuse = [name](std::string_view why) -> std::optional<CookedReader>
    {
        logError("Cannot read {}: {}. kay-cook --force makes it again", name, why);
        return std::nullopt;
    };
    const std::optional<CookedHeader> header = readHeader(file);
    if (!header)
    {
        return refuse("it is not a cooked file");
    }
    if (header->containerVersion != kCookedContainerVersion || header->kind != static_cast<u32>(kind) ||
        header->version != cookedVersion(kind))
    {
        return refuse(std::format("it is not a {} of the version this engine reads", toString(kind)));
    }
    if (header->fileSize != file.size())
    {
        return refuse(std::format("it has {} bytes instead of {}", file.size(), header->fileSize));
    }
    if (header->contentHash != hash64(file.subspan(kCookedHashedFrom)))
    {
        return refuse("its content is damaged");
    }
    // From here on something wrong means a file made by other means: the hash says that this is how it was
    // written.
    if (header->sectionCount > (file.size() - sizeof(CookedHeader)) / sizeof(CookedSection))
    {
        return refuse("its table is longer than the file");
    }
    CookedReader reader(file, *header);
    reader.m_sections.resize(header->sectionCount);
    const usize tableSize = reader.m_sections.size() * sizeof(CookedSection);
    if (tableSize > 0)
    {
        std::memcpy(reader.m_sections.data(), file.data() + sizeof(CookedHeader), tableSize);
    }
    for (const CookedSection& section : reader.m_sections)
    {
        if (section.offset % kCookedAlignment != 0 || section.offset < sizeof(CookedHeader) + tableSize ||
            section.offset > file.size() || section.size > file.size() - section.offset)
        {
            return refuse("one of its sections is outside the file");
        }
    }
    return reader;
}

const CookedSection* CookedReader::find(u32 id) const
{
    const auto found = std::ranges::find(m_sections, id, &CookedSection::id);
    return found != m_sections.end() ? &*found : nullptr;
}

std::span<const std::byte> CookedReader::bytes(const CookedSection& section) const
{
    return m_file.subspan(static_cast<usize>(section.offset), static_cast<usize>(section.size));
}

std::optional<Hash128> cookedKey(std::span<const std::byte> start, CookedKind kind)
{
    if (kind == CookedKind::Image)
    {
        return ktx2Key(start);
    }
    const std::optional<CookedHeader> header = readHeader(start);
    if (!header || header->containerVersion != kCookedContainerVersion ||
        header->kind != static_cast<u32>(kind) || header->version != cookedVersion(kind))
    {
        return std::nullopt;
    }
    return header->key;
}

} // namespace kay::assets
