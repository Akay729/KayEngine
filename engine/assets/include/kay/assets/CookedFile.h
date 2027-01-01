// SPDX-License-Identifier: MIT
#pragma once

// The container of the cooked files, what kay-cook makes of a source in the form the engine reads, but for
// the images, which are KTX2 files (Ktx2.h). A header, the table of the sections, and the sections, which are
// arrays of plain records. Offsets take the place of pointers, so a file is read at once and nothing in it is
// translated. Numbers are little-endian.
//
// kay::import writes these files (kay/import/CookedWriter.h); CookedReader opens them. The records inside are
// in CookedRecords.h, and what the engine makes of them in CookedAssets.h.

#include <array>
#include <cstddef>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/core/Types.h"

namespace kay::assets
{

// What a cooked file holds.
enum class CookedKind : u32
{
    Scene = 1,
    Mesh = 2,
    Image = 3, // a KTX2 file (Ktx2.h), not one of this container
    Collision = 4,
    Level = 5,
    Lightmaps = 6,   // of a level: where they are; their images are files of their own
    LightProbes = 7, // of a level
    Reflections = 8, // of a level: where its reflection probes are; their images are files of their own
};

// Each of them, for who goes through them all.
inline constexpr std::array<CookedKind, 8> kCookedKinds = {
    CookedKind::Scene, CookedKind::Mesh,      CookedKind::Image,       CookedKind::Collision,
    CookedKind::Level, CookedKind::Lightmaps, CookedKind::LightProbes, CookedKind::Reflections};

// "scene", "mesh", "image", "collision", "level", "lightmaps", "lightprobes", "reflections".
[[nodiscard]] std::string_view toString(CookedKind kind);
[[nodiscard]] std::optional<CookedKind> cookedKindFromText(std::string_view text);
// The name of the file of an asset: its Guid and ".kscene", ".kmesh", ".kcollision", ".klevel",
// ".klightmaps", ".klightprobes", ".kreflections" or, for an image, ".ktx2".
[[nodiscard]] std::string cookedFileName(const Guid& guid, CookedKind kind);
// The Guid of the shapes that the physics uses for a mesh: every cooked mesh has a file with them.
[[nodiscard]] Guid cookedCollisionGuid(const Guid& mesh);
// The Guid of the lightmaps of a level: it has a file with them when kay-bake has computed them.
[[nodiscard]] Guid cookedLightmapsGuid(const Guid& level);
// The Guid of its light probes, which kay-bake computes with the lightmaps.
[[nodiscard]] Guid cookedLightProbesGuid(const Guid& level);
// The Guid of its reflection probes, which kay-bake draws after them.
[[nodiscard]] Guid cookedReflectionsGuid(const Guid& level);

inline constexpr std::array<char, 4> kCookedMagic = {'K', 'A', 'Y', 'C'};
// Of the container: the header and the table.
inline constexpr u32 kCookedContainerVersion = 1;
// Where each section starts: a multiple of this.
inline constexpr usize kCookedAlignment = 16;

// The version of what is in a kind of file: it changes with it, and then kay-cook makes the files again. In
// this container it is in the header too, and a file with another version is refused.
[[nodiscard]] u32 cookedVersion(CookedKind kind);

struct CookedHeader
{
    std::array<char, 4> magic = kCookedMagic;
    u32 containerVersion = kCookedContainerVersion;
    u64 contentHash = 0; // hash64 of everything that follows it, to the end of the file
    u64 fileSize = 0;
    u32 kind = 0; // CookedKind
    u32 version = 0;
    Hash128 key; // of what the file was made from: kay-cook does not make it again while it stays the same
    u32 sectionCount = 0;
    std::array<u32, 3> reserved{};
};
static_assert(sizeof(CookedHeader) == 64 && std::is_trivially_copyable_v<CookedHeader>);
// Where the bytes of contentHash end.
inline constexpr usize kCookedHashedFrom = offsetof(CookedHeader, fileSize);

struct CookedSection
{
    u32 id = 0; // what it holds: an enum of the kind of file (CookedRecords.h)
    u32 elementSize = 0;
    u64 elementCount = 0;
    u64 offset = 0; // from the start of the file
    u64 size = 0;   // elementSize * elementCount, or less for a compressed section
};
static_assert(sizeof(CookedSection) == 32 && std::is_trivially_copyable_v<CookedSection>);

// A cooked file in memory, checked: what it says about itself is true, and every section is inside it. The
// records in the sections are not checked: that is up to who knows them.
class CookedReader
{
public:
    // Checks `file`, which must stay alive as long as the reader. nullopt, after logging why with `name`, for
    // a file that is not of this kind and version, is cut short or was changed.
    [[nodiscard]] static std::optional<CookedReader> open(std::span<const std::byte> file, CookedKind kind,
                                                          std::string_view name);

    [[nodiscard]] const Hash128& key() const { return m_header.key; }
    // nullptr when the file has no such section.
    [[nodiscard]] const CookedSection* find(u32 id) const;
    [[nodiscard]] std::span<const std::byte> bytes(const CookedSection& section) const;

    // The records of a section that is not compressed. nullopt when the section is not there, or its records
    // have another size.
    template <typename T>
        requires std::is_trivially_copyable_v<T>
    [[nodiscard]] std::optional<std::vector<T>> records(u32 id) const
    {
        const CookedSection* const section = find(id);
        if (section == nullptr || section->elementSize != sizeof(T) ||
            section->size / sizeof(T) != section->elementCount || section->size % sizeof(T) != 0)
        {
            return std::nullopt;
        }
        std::vector<T> values(static_cast<usize>(section->elementCount));
        if (!values.empty())
        {
            std::memcpy(values.data(), bytes(*section).data(), values.size() * sizeof(T));
        }
        return values;
    }

private:
    CookedReader(std::span<const std::byte> file, const CookedHeader& header) : m_file(file), m_header(header)
    {
    }

    std::span<const std::byte> m_file;
    CookedHeader m_header;
    std::vector<CookedSection> m_sections;
};

// The key of a cooked file (CookedHeader::key, ktx2Key) from its start, kCookedKeyBytes of it or all of a
// shorter file, without checking the rest: to know whether it is up to date. nullopt when it is not a cooked
// file of this kind and of the version this engine reads.
inline constexpr usize kCookedKeyBytes = 1024;
[[nodiscard]] std::optional<Hash128> cookedKey(std::span<const std::byte> start, CookedKind kind);

} // namespace kay::assets
