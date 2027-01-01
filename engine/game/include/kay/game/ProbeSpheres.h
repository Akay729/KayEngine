// SPDX-License-Identifier: MIT
// The light probes of a level and its reflection probes as something to look at: small white spheres and
// mirrors among the objects.
#pragma once

#include "kay/assets/LightProbes.h"
#include "kay/assets/ReflectionProbes.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/render/DebugDraw.h"
#include "kay/render/RenderView.h"

namespace kay::game
{

// The spheres are this wide, as a part of the distance between two probes.
inline constexpr f32 kProbeSphereRadius = 0.1f;
// Those of the probes within this many times that distance from the camera are there, at most about 7,000:
// with the half meter that levels start with, 6 meters.
inline constexpr f32 kProbeSpheresReach = 12.0f;
// Of the mirrors, in meters.
inline constexpr f32 kMirrorSphereRadius = 0.2f;

// One white, matte sphere with a radius of 1 meter: a mesh for render::GpuAssets::addAsset.
[[nodiscard]] assets::SceneAsset makeProbeSphere();

// Adds to `view` a sphere for each of `probes` around its camera, lit by that probe alone
// (RenderInstance::ambientLight) and by the lights of the frame: what a small object looks like there. They
// cast no shadow. A probe inside something has no light to show, and gets a red cross in `draw`. `sphere` is
// the number of the mesh of makeProbeSphere. After LevelLight::lightInstances, which would light them again.
// Returns how many spheres it has added.
u32 addProbeSpheres(render::RenderView& view, render::DebugDraw& draw, const assets::LightProbes& probes,
                    u32 sphere);

// One sphere with a radius of 1 meter that reflects everything: a mesh for render::GpuAssets::addAsset.
[[nodiscard]] assets::SceneAsset makeMirrorSphere();

// Adds to `view` a mirror where each of `probes` was drawn from, which shows its image as the surfaces around
// reflect it, and its box to `draw`. They cast no shadow. `sphere` is the number of the mesh of
// makeMirrorSphere.
void addReflectionSpheres(render::RenderView& view, render::DebugDraw& draw,
                          const assets::ReflectionProbes& probes, u32 sphere);

} // namespace kay::game
