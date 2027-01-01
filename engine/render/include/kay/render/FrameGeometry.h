// SPDX-License-Identifier: MIT
#pragma once

#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/GpuLightmaps.h"
#include "kay/render/RenderView.h"
#include "kay/rhi/Device.h"
#include "kay/rhi/Pipeline.h"

namespace kay::render
{

// The pipelines a pass needs to draw any part of any mesh, numbered from 0: back faces culled, front faces
// culled (for the transforms that mirror the mesh, and so turn its winding) or none (double-sided materials),
// each opaque or with an alpha mask.
inline constexpr u32 kPartVariantCount = 6;

struct PartVariant
{
    rhi::CullMode cullMode = rhi::CullMode::Back;
    bool masked = false; // the fragment shader discards by the alpha of the material

    // The variant with this number, below kPartVariantCount.
    [[nodiscard]] static PartVariant fromIndex(u32 index);
    [[nodiscard]] u32 index() const;
};

// A part of the mesh of an instance: one draw call.
struct FramePart
{
    u32 variant = 0;       // the number of the PartVariant that draws it
    u32 instance = 0;      // into RenderView::instances, and into the buffer with their data
    u32 mesh = 0;          // into GpuAssets' meshes
    u32 part = 0;          // into the mesh's parts
    bool mirrored = false; // the instance's transform mirrors the mesh
    // The instance was elsewhere in the frame before (RenderInstance::previousWorld): only such a part needs
    // its own velocity, for the others the camera's movement is enough.
    bool moving = false;
    bool shadowOnly = false; // RenderInstance::shadowOnly
    bool castsShadow = true; // RenderInstance::castsShadow
    u32 lightmap = 0;        // where its lightmap is (GpuLightmaps::find); 0 without one
    u32 ambientLight = 0;    // RenderInstance::ambientLight, in the frames that use it; 0 without one
    // The material is transparent (assets::AlphaMode::Blend): the pass "Transparent" draws it. Its variant is
    // the one with an alpha mask, for the shadow map.
    bool transparent = false;
    f32 scale = 1.0f; // the most that the instance's transform stretches the mesh, in any direction
    // Only for a transparent part: how far the center of the box of its mesh is from the camera, in meters.
    f32 cameraDistance = 0.0f;
    math::Aabb bounds; // in world space; empty when the part has no box
};

// Where the parts are seen from, to choose their levels of detail: a camera, or a light that casts a shadow.
struct DetailView
{
    math::Vec3 position{0.0f};
    // The pixels, or the texels of the shadow map, that one meter takes one meter away: half the height of
    // the image over the tangent of half the vertical field of view.
    f32 pixelsPerMeter = 0.0f;
    // How far from where it should be a surface may be drawn, in pixels.
    f32 maxError = 1.0f;

    // The view of a camera with this projection and an image of this height.
    [[nodiscard]] static DetailView of(const math::Vec3& position, const math::Mat4& projection,
                                       u32 imageHeight, f32 maxError);
};

// Which parts a pass draws.
enum class PartGroup : u8
{
    Opaque,      // what the camera sees, with the alpha masks and without the transparent parts
    Transparent, // the transparent parts that the camera sees
    Shadow,      // what the light that casts the shadow sees: RenderInstance::shadowOnly too, and everything
                 // but what has no RenderInstance::castsShadow
};

// A part that a pass draws, with the indices of the level of detail chosen for it.
struct VisiblePart
{
    u32 part = 0; // into FrameGeometry::parts
    u32 firstIndex = 0;
    u32 indexCount = 0;
};

// What a pass draws of a FrameGeometry.
struct VisibleParts
{
    std::vector<VisiblePart> parts; // in the order of FrameGeometry::parts
    u32 culledCount = 0;            // those of the group that were left out
    u64 triangleCount = 0;
};

// What a frame draws, made ready for its passes: the data of the instances of the RenderView, in a buffer
// that the shaders read, and the list of the parts of their meshes, each with its box in the world. A pass
// compares the boxes with the frustum of its camera, or of its light, and draws the parts inside
// (partsInside). Renderer owns one; a program that builds its frame from the passes, such as a test, creates
// its own. Created after the Device and destroyed before it.
class FrameGeometry
{
public:
    explicit FrameGeometry(rhi::Device& device);
    // Destroys the buffers; the device lets them go once the GPU has finished with them.
    ~FrameGeometry();
    FrameGeometry(FrameGeometry&& other) noexcept;
    FrameGeometry& operator=(FrameGeometry&& other) noexcept;
    FrameGeometry(const FrameGeometry&) = delete;
    FrameGeometry& operator=(const FrameGeometry&) = delete;

    // Takes in the instances of `view`, whose meshes are in `assets`; an instance whose mesh is not there is
    // skipped. Call it once per frame, before the passes that draw them: the buffers rotate over
    // rhi::kFramesInFlight frames, and the one written now was last read by the frame that finished
    // kFramesInFlight frames ago. With `lightmaps` the parts know where theirs are (FramePart::lightmap), and
    // with `ambientLights` which light of the view they have around them (FramePart::ambientLight). False
    // (logged) when the buffer cannot be created: then there is nothing to draw.
    [[nodiscard]] bool update(const RenderView& view, const GpuAssets& assets,
                              const GpuLightmaps* lightmaps = nullptr, bool ambientLights = false);

    // About the last update. The parts of all the instances: first the opaque ones, those of one variant next
    // to each other, so that a pass binds each pipeline once, and within a variant in the order of the view;
    // then the transparent ones, in the order of the view.
    [[nodiscard]] std::span<const FramePart> parts() const;
    // The address (Device::bufferAddress) of the data of the instances, one after the other as in the view:
    // Instance in shaders/gbuffer.slang. 0 when there are no instances.
    [[nodiscard]] u64 instanceData() const;
    // The address of RenderView::ambientLights for the shaders, AmbientLight in shaders/common/probes.slang:
    // FramePart::ambientLight counts from there, and its 0 is no light. Without them it is still the address
    // of some memory, which a shader may read and not use; 0 when there are no instances.
    [[nodiscard]] u64 ambientLightData() const;
    // The instances skipped because their mesh is unknown.
    [[nodiscard]] u32 skippedInstances() const;
    // The bytes of system memory that the lists of the parts hold.
    [[nodiscard]] u64 systemMemoryBytes() const;

    // Fills `visible` with the parts of `group` that are seen through `frustum`. It leaves out those whose
    // box is all behind one of the planes; a part without a box is always in. Without a frustum, all of them.
    // With `detail`, each part has the simplest of its levels of detail whose error, at the distance of the
    // nearest point of its box, stays within DetailView::maxError; without, all of its triangles. The
    // distance does not depend on where the camera looks, so turning it changes no level. `assets` are those
    // of the last update.
    void partsInside(const GpuAssets& assets, const std::optional<math::Frustum>& frustum,
                     const std::optional<DetailView>& detail, VisibleParts& visible,
                     PartGroup group = PartGroup::Opaque) const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render
