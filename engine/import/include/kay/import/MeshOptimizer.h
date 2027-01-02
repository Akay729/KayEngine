// SPDX-License-Identifier: MIT
#pragma once

#include "kay/assets/SceneAsset.h"

namespace kay::import
{

struct MeshOptimizerOptions
{
    // Make the levels of detail (assets::MeshPart::lods).
    bool levelsOfDetail = true;
    // Look for the parts that are closed surfaces (assets::MeshPart::closed).
    bool closedParts = true;
};

// Prepares a mesh for the GPU, with meshoptimizer. The triangles, their winding and their vertices stay the
// same; what changes is:
// - the vertices that are equal to the last bit become one, and those that no triangle uses go;
// - the triangles of each part are in the order that makes the GPU transform the fewest vertices twice, then,
// as
//   far as that allows, in the one that draws first what covers the rest;
// - the vertices are in the order the triangles want them;
// - each part has its levels of detail, whose indices follow those of all the parts, and knows whether it is
//   closed and how dense its uvs are.
// What was in `lods`, `closed` and `uvDensity` is lost. The same mesh and options always give the same
// result.
void optimizeMesh(assets::SceneMesh& mesh, const MeshOptimizerOptions& options = {});

// Whether the triangles of `part` are the whole surface of one or more solids, with their front faces
// outside: each edge belongs to two triangles, which run along it in opposite directions, and each piece
// encloses a positive volume. Vertices in the same place count as one. A wall made of a single plane, a leaf
// or a box open on one side are not closed.
[[nodiscard]] bool isClosedPart(const assets::SceneMesh& mesh, const assets::MeshPart& part);

// assets::MeshPart::uvDensity of `part`: the square root of the uv area over that of the triangles, in the
// twentieth of its surface where it is lowest. The triangles on a single point of the image do not count.
[[nodiscard]] f32 measureUvDensity(const assets::SceneMesh& mesh, const assets::MeshPart& part);

} // namespace kay::import
