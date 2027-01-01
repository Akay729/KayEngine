// SPDX-License-Identifier: MIT
#pragma once

#include <array>

#include "kay/core/Handle.h"
#include "kay/core/Types.h"
#include "kay/rhi/Buffer.h"

// What the rays of a shader (ray queries) can hit. Only for the devices created with DeviceDesc::rayQueries
// on a GPU that has them (Device::rayQueriesSupported): the tools, never the game.

namespace kay::rhi
{

struct AccelerationStructureTag;
// The triangles of a mesh, or the meshes of a scene, sorted so that a ray finds what it hits without looking
// at all of them. Owned by the Device that created it. Shaders get that of a scene by its address
// (Device::accelerationStructureAddress): RaytracingAccelerationStructure(address) in Slang.
using AccelerationStructureHandle = Handle<AccelerationStructureTag>;

// Triangles of a mesh that share their material: a range of its indices.
struct RayGeometry
{
    // The position, three f32, at the start of each vertex. Both buffers are created with
    // BufferDesc::rayGeometry, and are only read while the structure is built.
    BufferHandle vertices;
    u32 vertexStride = 0; // bytes, a multiple of 4
    u32 vertexCount = 0;
    BufferHandle indices; // u32, three for each triangle, counter-clockwise from the front
    u32 firstIndex = 0;
    u32 indexCount = 0;
    // False: the shader decides at each triangle whether the ray goes on, for the materials with holes.
    bool opaque = true;
};

// A mesh in a scene.
struct RayInstance
{
    AccelerationStructureHandle mesh; // of Device::createRayMesh; it must live as long as the scene
    // The rows of the matrix that takes the mesh into the world, without the last, which is 0 0 0 1. One that
    // mirrors the mesh changes nothing of which side of a triangle is its front.
    std::array<f32, 12> worldFromObject{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f,
                                        0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
    u32 number = 0; // for the shader (CommittedInstanceID), less than 2^24
};

} // namespace kay::rhi
