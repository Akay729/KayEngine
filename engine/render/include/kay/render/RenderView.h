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
};

// Everything render draws in a frame, copied out of the program's scene: render does not know scene
// (ARCHITECTURE.md §3), so the renderer can be tested on its own and, later, run on another thread. Plain
// data, rebuilt every frame: clear() keeps the memory of the lists.
struct RenderView
{
    RenderCamera camera;
    std::vector<RenderInstance> instances;
    std::vector<RenderLight> lights;

    void clear()
    {
        camera = {};
        instances.clear();
        lights.clear();
    }
};

} // namespace kay::render
