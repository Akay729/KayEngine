// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <vector>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"

namespace kay::render
{

// The camera of a frame.
struct RenderCamera
{
    math::Mat4 view{1.0f};       // from world space to the camera's, where it looks along -Z
    math::Mat4 projection{1.0f}; // from the camera's space to clip space: reversed Z, far plane at infinity
    math::Vec3 position{0.0f};   // in world space, meters
    // The near plane of `projection`, in meters: a depth d is at the distance nearPlane / d from the camera.
    f32 nearPlane = 0.1f;
    // The exposure value of the camera, EV100, for ExposureMode::Camera: a room in the evening by default.
    f32 ev100 = 6.0f;
    // projection * view of the frame before, without the jitter: how far each pixel has moved since then
    // (the velocity, for the TAA). nullopt when there was none, or after a cut: as this frame's.
    std::optional<math::Mat4> previousClipFromWorld;
};

// A mesh to draw, placed in the world.
struct RenderInstance
{
    RenderInstance() = default;
    // `mesh` at `worldTransform`, which was at `previous` in the frame before (nullopt: at `worldTransform`).
    RenderInstance(u32 meshNumber, const math::Mat4& worldTransform,
                   const std::optional<math::Mat4>& previous = std::nullopt)
        : mesh(meshNumber), world(worldTransform), previousWorld(previous)
    {
    }

    // The program's number for the mesh: the same it gave the scene, for example its index in the list of
    // meshes loaded on the GPU.
    u32 mesh = 0;
    // From the mesh's space to world space. A negative determinant mirrors the mesh: its front faces are then
    // clockwise.
    math::Mat4 world{1.0f};
    // `world` in the frame before, for the velocity. nullopt when the instance did not exist then: as
    // `world`.
    std::optional<math::Mat4> previousWorld;
    // The program's own number for who it is, which Renderer::takePick gives back.
    u32 id = 0;
    // The camera cannot see it, as an object in a room behind a wall, but the light that casts the shadow
    // can: only the shadow map has it (ShadowPass).
    bool shadowOnly = false;
    // The light that casts the shadow goes through it, as with a mark that the program adds to the scene.
    bool castsShadow = true;
    // Who it is in the lightmaps (GpuLightmaps), assets::LightmapPlace::node; 0: it has none.
    u32 lightmap = 0;
    // The light around it, for what has no lightmap: its number in RenderView::ambientLights plus 1. 0: the
    // uniform ambient light of the settings.
    u32 ambientLight = 0;
};

// A light in world space (KHR_lights_punctual, as assets::Light).
struct RenderLight
{
    assets::LightType type = assets::LightType::Point;
    math::Vec3 position{0.0f};               // meters; directional lights have none
    math::Vec3 direction{0.0f, 0.0f, -1.0f}; // unit vector the light shines along; point lights have none
    math::Vec3 color{1.0f};                  // linear RGB
    f32 intensity = 1.0f;                    // candela; lux for directional lights
    f32 range = 0.0f;                        // meters; 0 means no limit
    f32 innerConeAngle = 0.0f; // spot lights: radians from the axis where the light starts to fade
    f32 outerConeAngle = math::kPi / 4.0f; // and where it ends
    // Casts a shadow, through a shadow map (ShadowPass). Only a spot light can, and only one per frame: the
    // first such spot among the lights LightingPass uses. Off by default: the program chooses the light.
    bool castsShadow = false;
    // What the lightmaps have of it. With BakeMode::Baked they have everything: the frames that show them
    // leave the light out.
    assets::BakeMode bakeMode = assets::BakeMode::Mixed;
};

// Everything render draws in a frame, copied out of the program's scene: render does not know scene
// (ARCHITECTURE.md §3), so the renderer can be tested on its own and, later, run on another thread. Plain
// data, rebuilt every frame: clear() keeps the memory of the lists.
struct RenderView
{
    RenderCamera camera;
    std::vector<RenderInstance> instances;
    std::vector<RenderLight> lights;
    // The light that reaches some instances from all around them, as the probes of a level have it
    // (RenderInstance::ambientLight): the illuminance, in lux, of their sides that face each direction. It
    // has what the lightmaps have too, the lamps that are all in them (assets::BakeMode::Baked) included, so
    // only the frames that show lightmaps use it.
    std::vector<math::SphericalHarmonics> ambientLights;
    // Linear color of the image where nothing is drawn: a luminance, in cd/m², as all the light of the frame.
    math::Vec3 background{0.0f};
    // The time since the frame before this one, in seconds: the automatic exposure adapts by it. 0 stops the
    // adaptation.
    f32 deltaSeconds = 0.0f;
    // The camera has jumped since the frame before, to another place or another scene: what the frames before
    // showed has nothing to do with this one, and the TAA forgets its history. Leave
    // camera.previousClipFromWorld empty too.
    bool cameraCut = false;

    void clear()
    {
        camera = {};
        instances.clear();
        lights.clear();
        ambientLights.clear();
        background = math::Vec3(0.0f);
        deltaSeconds = 0.0f;
        cameraCut = false;
    }
};

} // namespace kay::render
