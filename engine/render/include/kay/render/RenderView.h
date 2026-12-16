// SPDX-License-Identifier: MIT
#pragma once

#include <vector>

#include "kay/assets/SceneAsset.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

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
};

// A mesh to draw, placed in the world.
struct RenderInstance
{
    // The program's number for the mesh: the same it gave the scene, for example its index in the list of
    // meshes loaded on the GPU.
    u32 mesh = 0;
    // From the mesh's space to world space. A negative determinant mirrors the mesh: its front faces are then
    // clockwise.
    math::Mat4 world{1.0f};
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
};

// Everything render draws in a frame, copied out of the program's scene: render does not know scene
// (ARCHITECTURE.md §3), so the renderer can be tested on its own and, later, run on another thread. Plain
// data, rebuilt every frame: clear() keeps the memory of the lists.
struct RenderView
{
    RenderCamera camera;
    std::vector<RenderInstance> instances;
    std::vector<RenderLight> lights;
    // Linear color of the image where nothing is drawn: a luminance, in cd/m², as all the light of the frame.
    math::Vec3 background{0.0f};
    // The time since the frame before this one, in seconds: the automatic exposure adapts by it. 0 stops the
    // adaptation.
    f32 deltaSeconds = 0.0f;

    void clear()
    {
        camera = {};
        instances.clear();
        lights.clear();
        background = math::Vec3(0.0f);
        deltaSeconds = 0.0f;
    }
};

} // namespace kay::render
