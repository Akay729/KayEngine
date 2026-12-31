// SPDX-License-Identifier: MIT
#pragma once

// The .meta file that stands beside each source, "room.glb.meta" for "room.glb": the Guid of the asset and
// how to import it. kay-cook writes it the first time it sees the source; from then on it belongs to who
// makes the content, who keeps it in the repository with the source: without it the asset would get another
// Guid.

#include <optional>
#include <string>
#include <string_view>

#include "kay/assets/CookedFile.h"
#include "kay/assets/Image.h"
#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/import/MeshOptimizer.h"

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::cook
{

struct AssetMeta
{
    Guid guid;
    // Of a scene: "levelsOfDetail" and "closedParts", both true unless the file says otherwise.
    import::MeshOptimizerOptions meshes;
    // Of an image that no scene uses: "colorSpace", "srgb" (the default) or "linear". The images of a scene
    // have the one that their use asks for.
    assets::ColorSpace colorSpace = assets::ColorSpace::Srgb;
};

// The path of the .meta of `source`.
[[nodiscard]] std::string metaPath(std::string_view source);

// Reads the .meta of `source`, a path of `files` such as "content:/scenes/room.glb", or writes a new one when
// there is none. nullopt, after logging why, when it cannot be read or written: a file with a mistake is
// never replaced, because its Guid would be lost.
[[nodiscard]] std::optional<AssetMeta> loadOrCreateMeta(const io::FileSystem& files, std::string_view source,
                                                        assets::CookedKind kind);

// Adds to `hasher` everything of `meta` that changes what is cooked.
void addTo(Hasher& hasher, const AssetMeta& meta);

} // namespace kay::cook
