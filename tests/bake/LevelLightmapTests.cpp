// SPDX-License-Identifier: MIT
// From a level to the texels of its lightmaps, as kay-cook and the baker do it, with the small test level
// (tests/scene/data/level.glb).
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "kay/assets/CookedAssets.h"
#include "kay/assets/SceneAsset.h"
#include "kay/bake/LightmapAtlas.h"
#include "kay/bake/LightmapGBuffer.h"
#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/import/Gltf.h"
#include "kay/import/LevelImport.h"
#include "kay/import/LightmapUnwrap.h"
#include "kay/import/MeshOptimizer.h"
#include "kay/math/Math.h"
#include "kay/scene/Level.h"
#include "kay/scene/LevelLightmaps.h"

using kay::f32;
using kay::f64;
using kay::Guid;
using kay::u32;
using kay::usize;
using kay::assets::CookedScene;
using kay::assets::MeshPart;
using kay::assets::MeshVertex;
using kay::assets::SceneAsset;
using kay::assets::SceneMesh;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::math::Vec4;
using kay::scene::Level;

namespace
{

// In square meters, where the node puts it.
[[nodiscard]] f64 surfaceOf(const SceneMesh& mesh, const Mat4& world)
{
    f64 surface = 0.0;
    const auto at = [&](u32 index)
    {
        const MeshVertex& vertex = mesh.vertices[mesh.indices[index]];
        return Vec3(world * Vec4(vertex.position[0], vertex.position[1], vertex.position[2], 1.0f));
    };
    for (const MeshPart& part : mesh.parts)
    {
        for (u32 first = part.firstIndex; first < part.firstIndex + part.indexCount; first += 3)
        {
            const Vec3 a = at(first);
            surface += 0.5 * f64{glm::length(glm::cross(at(first + 1) - a, at(first + 2) - a))};
        }
    }
    return surface;
}

} // namespace

TEST_CASE("bake: every still object of a level has texels of its own, at the density of the level")
{
    std::optional<SceneAsset> file =
        kay::import::loadGltf(std::filesystem::path(KAY_TEST_DATA_DIR) / "scene" / "data" / "level.glb");
    REQUIRE(file.has_value());
    const Guid guid = kay::derivedGuid({}, "test", "level");
    CookedScene model;
    model.meshes = kay::assets::cookedMeshGuids(guid, file->meshes);
    Level level = kay::import::levelFromScene(*file, {}, {guid, "level.glb"});
    level.lightmaps.texelsPerMeter = 8.0f;
    level.lightmaps.pageSide = 1024;
    // One that moves, and one without a lightmap.
    std::vector<usize> placed;
    for (usize i = 0; i < level.nodes.size(); ++i)
    {
        if (level.nodes[i].mesh.isValid())
        {
            placed.push_back(i);
        }
    }
    REQUIRE(placed.size() > 10);
    level.nodes[placed[3]].mass = 5.0f;
    level.nodes[placed[7]].lightmapDensity = 0.0f;
    const std::vector<bool> lit = kay::scene::lightmapNodes(level);

    // As kay-cook.
    std::map<Guid, kay::scene::LightmapNeed> needs;
    kay::scene::addLightmapNeeds(level, needs);
    for (usize i = 0; i < file->meshes.size(); ++i)
    {
        if (const auto need = needs.find(model.meshes[i]); need != needs.end())
        {
            CAPTURE(file->meshes[i].name);
            CHECK((kay::import::unwrapLightmap(file->meshes[i],
                                               {need->second.texelsPerUnit, need->second.maxSide}) !=
                   kay::import::LightmapLayoutSource::None));
            const kay::import::LightmapLayoutReport report =
                kay::import::checkLightmapLayout(file->meshes[i]);
            CHECK(report.folded == 0);
            CHECK(report.shared == 0);
        }
        kay::import::optimizeMesh(file->meshes[i]);
    }
    model.asset = std::move(*file);
    std::vector<CookedScene> models;
    models.push_back(std::move(model));
    const std::optional<CookedScene> built = kay::scene::buildLevel(level, std::move(models), "test");
    REQUIRE(built.has_value());
    const SceneAsset& asset = built->asset;

    const auto atlas = kay::bake::buildLightmapAtlas(level, asset);
    REQUIRE(atlas.has_value());
    REQUIRE(atlas->regions.size() == level.nodes.size());
    for (usize i = 0; i < level.nodes.size(); ++i)
    {
        CAPTURE(level.nodes[i].name);
        CHECK(atlas->regions[i].isValid() == lit[i]);
    }

    const kay::bake::LightmapGBuffer gbuffer = kay::bake::buildLightmapGBuffer(*atlas, asset, nullptr);
    const auto placeOf = [](const kay::bake::LightmapTexel& texel)
    {
        return std::tuple(texel.page, texel.y, texel.x);
    };
    CHECK(std::ranges::adjacent_find(gbuffer.texels, std::ranges::greater_equal{}, placeOf) ==
          gbuffer.texels.end()); // in order, and none twice
    std::vector<f64> covered(level.nodes.size(), 0.0);
    for (const kay::bake::LightmapTexel& texel : gbuffer.texels)
    {
        covered[texel.node] += f64{texel.coveredFraction()};
    }
    // The density, of each object: its surface on the lightmap next to that in space. The nodes of this level
    // are not scaled, so none has more texels because of the others; the small pieces have some more, because
    // none is narrower than a texel.
    f64 least = 1e9;
    f64 most = 0.0;
    for (usize i = 0; i < level.nodes.size(); ++i)
    {
        CHECK((covered[i] > 0.0) == lit[i]);
        if (lit[i])
        {
            const f64 density = std::sqrt(
                covered[i] / surfaceOf(asset.meshes[asset.nodes[i].mesh],
                                       kay::math::matrixFromColumns(asset.nodes[i].worldTransform)));
            least = std::min(least, density);
            most = std::max(most, density);
        }
    }
    CAPTURE(least);
    CAPTURE(most);
    CHECK(least > 0.95 * 8.0);
    CHECK(most < 1.25 * 8.0);
}
