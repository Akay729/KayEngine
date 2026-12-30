// SPDX-License-Identifier: MIT
#pragma once

#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/render/GpuAssets.h"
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
    math::Aabb bounds; // in world space; empty when the part has no box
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
    // kFramesInFlight frames ago. False (logged) when the buffer cannot be created: then there is nothing to
    // draw.
    [[nodiscard]] bool update(const RenderView& view, const GpuAssets& assets);

    // About the last update. The parts of all the instances, those of one variant next to each other, so that
    // a pass binds each pipeline once, and within a variant in the order of the view.
    [[nodiscard]] std::span<const FramePart> parts() const;
    // The address (Device::bufferAddress) of the data of the instances, one after the other as in the view:
    // Instance in shaders/gbuffer.slang. 0 when there are no instances.
    [[nodiscard]] u64 instanceData() const;
    // The instances skipped because their mesh is unknown.
    [[nodiscard]] u32 skippedInstances() const;
    // The bytes of system memory that the lists of the parts hold.
    [[nodiscard]] u64 systemMemoryBytes() const;

    // Fills `visible` with the parts that can be seen through `frustum`, as numbers into parts() and in its
    // order. It leaves out those whose box is all behind one of the planes; a part without a box is always
    // in. Without a frustum, all of them.
    void partsInside(const std::optional<math::Frustum>& frustum, std::vector<u32>& visible) const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::render
