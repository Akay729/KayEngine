// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kay/assets/CookedFile.h"
#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/core/Types.h"

namespace kay::io
{
class FileSystem;
class Json;
} // namespace kay::io

namespace kay::assets
{

// The folder of the cooked files inside the content folder, and the name of their index.
inline constexpr std::string_view kCookedFolder = ".cooked";
inline constexpr std::string_view kCookedIndexName = "index.json";

// A file that kay-cook made.
struct CookedFileEntry
{
    Guid guid;
    CookedKind kind = CookedKind::Scene;
    u64 bytes = 0;

    [[nodiscard]] bool operator==(const CookedFileEntry& other) const = default;
};

// A source and what was made of it.
struct CookedSource
{
    std::string path; // inside the content folder, with "/": "scenes/room.glb"
    Guid guid;        // of the asset that stands for the source: the scene, or the image
    CookedKind kind = CookedKind::Scene;
    // Of the source, the files it depends on, its settings and the version of the cooker.
    Hash128 key;
    // The other files the source is made of, such as the .bin and the images of a .gltf: paths like `path`.
    std::vector<std::string> dependencies;
    // Every file made of it, the asset itself first.
    std::vector<CookedFileEntry> files;

    [[nodiscard]] bool operator==(const CookedSource& other) const = default;
};

// The list of what kay-cook has made, in index.json beside the cooked files: the engine finds an asset there
// by the path of its source, and the cooker what is already up to date.
class CookedIndex
{
public:
    // Reads the index of `folder`, such as "content:/.cooked". nullopt when there is none, which is not
    // logged: the content has not been cooked; and when it cannot be read, which is.
    [[nodiscard]] static std::optional<CookedIndex> load(const io::FileSystem& files,
                                                         std::string_view folder);
    [[nodiscard]] static std::optional<CookedIndex> fromJson(const io::Json& json, std::string_view name);
    [[nodiscard]] io::Json toJson() const;

    // nullptr when that source has not been cooked.
    [[nodiscard]] const CookedSource* find(std::string_view path) const;

    // In the order of their paths.
    [[nodiscard]] const std::vector<CookedSource>& sources() const { return m_sources; }
    void setSources(std::vector<CookedSource> sources);

private:
    std::vector<CookedSource> m_sources;
};

} // namespace kay::assets
