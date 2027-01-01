// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <span>
#include <string_view>
#include <type_traits>
#include <vector>

#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedFile.h"
#include "kay/assets/LightProbes.h"
#include "kay/assets/Lightmaps.h"
#include "kay/assets/ReflectionProbes.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/core/Types.h"

namespace kay::scene
{
struct Level;
} // namespace kay::scene

namespace kay::import
{

// Puts together a cooked file (kay/assets/CookedFile.h), a section at a time.
class CookedWriter
{
public:
    // `elementCount` records of `elementSize` bytes, which take the space of `bytes`: less than all of them
    // when they are compressed.
    void add(u32 id, usize elementSize, usize elementCount, std::span<const std::byte> bytes);

    template <typename T>
        requires std::is_trivially_copyable_v<T>
    void add(u32 id, std::span<const T> records)
    {
        add(id, sizeof(T), records.size(), std::as_bytes(records));
    }

    // The whole file, with `key` in its header.
    [[nodiscard]] std::vector<std::byte> finish(assets::CookedKind kind, const Hash128& key) const;

private:
    struct Section
    {
        assets::CookedSection record; // without the offset
        std::vector<std::byte> bytes;
    };
    std::vector<Section> m_sections;
};

// The files that assets::readCookedMesh, readCookedCollision and readCookedScene read; those of the images
// are KTX2 files (Ktx2Writer.h). `key` says what they were made from (assets::CookedHeader::key).
[[nodiscard]] std::vector<std::byte> writeCookedMesh(const assets::SceneMesh& mesh, const Hash128& key);
[[nodiscard]] std::vector<std::byte> writeCookedCollision(const assets::CookedCollision& collision,
                                                          const Hash128& key);
// The one that scene::readCookedLevel reads.
[[nodiscard]] std::vector<std::byte> writeCookedLevel(const scene::Level& level, const Hash128& key);
// The one that assets::readCookedLightmaps reads.
[[nodiscard]] std::vector<std::byte> writeCookedLightmaps(const assets::Lightmaps& lightmaps,
                                                          const Hash128& key);
// The one that assets::readCookedLightProbes reads.
[[nodiscard]] std::vector<std::byte> writeCookedLightProbes(const assets::LightProbes& probes,
                                                            const Hash128& key);
// The one that assets::readCookedReflections reads.
[[nodiscard]] std::vector<std::byte> writeCookedReflections(const assets::ReflectionProbes& probes,
                                                            const Hash128& key);
// Of the meshes and of the images of `scene` only the names count: what is in them has files of its own,
// which `meshes` and `images` name in the same order.
[[nodiscard]] std::vector<std::byte> writeCookedScene(const assets::SceneAsset& scene,
                                                      std::span<const Guid> meshes,
                                                      std::span<const Guid> images, const Hash128& key);

} // namespace kay::import
