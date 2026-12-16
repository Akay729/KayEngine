// SPDX-License-Identifier: MIT
// What the passes that draw meshes read of them: the vertices of render::GpuAssets and the instances of
// render::FrameGeometry, through buffer addresses (shaders/gbuffer.slang, shaders/shadow.slang). Import it with
// `import common.mesh;`.
module mesh;

// kay::assets::MeshVertex: 48 bytes, scalar layout.
public struct Vertex
{
    public float3 position;
    public float3 normal;
    public float2 uv;
    public float4 tangent; // xyz along u; w the handedness, 0 when the mesh has no tangents
};

// Scalar layout, 164 bytes. Mirrored by GpuInstance in engine/render/src/GpuTypes.h.
public struct Instance
{
    public float4x4 worldFromObject;
    public float3x3 normalFromObject;        // math::normalMatrix(worldFromObject)
    public float4x4 previousWorldFromObject; // worldFromObject in the frame before, for the velocity
};

// Bit of the flags of a draw: the instance's transform mirrors the mesh (negative determinant).
public static const uint kInstanceMirrored = 1;
