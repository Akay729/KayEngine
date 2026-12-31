// SPDX-License-Identifier: MIT
#pragma once

// The .meta file that stands beside each source, "room.glb.meta" for "room.glb": the Guid of the asset and
// how to import it. kay-cook writes it the first time it sees the source; from then on it belongs to who
// makes the content, who keeps it in the repository with the source: without it the asset would get another
// Guid.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kay/assets/CookedFile.h"
#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/core/Types.h"
#include "kay/import/MeshOptimizer.h"
#include "kay/import/TextureBuilder.h"

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::cook
{

// A material of a scene that is transparent although its file does not say so.
struct TransparentMaterial
{
    std::string name;
    f32 alpha = 1.0f; // of the base color factor; the alpha of its image is not read
};

struct AssetMeta
{
    Guid guid;
    // Of a scene: "levelsOfDetail" and "closedParts", both true unless the file says otherwise.
    import::MeshOptimizerOptions meshes;
    // Of both, for the images: "compressTextures", true, and "textureReduction", 0
    // (TextureOptions::reduction). Of an image that no scene uses also "use", a name of TextureUse,
    // "colorAndAlpha" unless the file says otherwise. In a scene the materials say how they use each image.
    import::TextureOptions textures;
    // Of a scene: "transparentMaterials", an object with the name of each material and its alpha, from 0 to
    // 1, to correct a file that one cannot change. None, unless the file has them.
    std::vector<TransparentMaterial> transparentMaterials;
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
void addTo(Hasher& hasher, const import::TextureOptions& options);

} // namespace kay::cook
