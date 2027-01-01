// SPDX-License-Identifier: MIT
#pragma once

// From the picture of a reflection probe to the levels of its cubemap: what surfaces of each roughness
// reflect of it.

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/rhi/Pipeline.h"

namespace kay::rhi
{
class Device;
} // namespace kay::rhi

namespace kay::bake
{

// The mean of a picture over all the directions, as a luminance. `pixels` are six faces of `side` x `side`,
// one after the other (math::cubeDirection).
[[nodiscard]] f32 meanLuminance(std::span<const math::Vec3> pixels, u32 side);

// On the GPU. Destroyed before the Device.
class ReflectionFilter
{
public:
    // `shader` is the SPIR-V of the filter (bin/shaders/reflection_filter.spv). nullopt, after logging why,
    // when the GPU cannot run it.
    [[nodiscard]] static std::optional<ReflectionFilter> create(rhi::Device& device,
                                                                std::span<const std::byte> shader);
    ~ReflectionFilter();
    ReflectionFilter(ReflectionFilter&& other) noexcept;
    ReflectionFilter& operator=(ReflectionFilter&& other) noexcept;
    ReflectionFilter(const ReflectionFilter&) = delete;
    ReflectionFilter& operator=(const ReflectionFilter&) = delete;

    // The assets::reflectionLevelCount(side) levels of the cubemap, each half the side of the one before: the
    // first is `pixels`, and the one number i is for the perceptual roughness i / (count - 1). In each
    // direction there is what the lobe of the GGX gathers when it is looked at from the front, a mean: an
    // even picture stays as it is. Waits for the GPU, which works a fraction of a second at a time: not while
    // commands are recorded. nullopt, after logging why, when there is no memory for it or the GPU fails.
    [[nodiscard]] std::optional<std::vector<std::vector<math::Vec3>>>
    levels(std::span<const math::Vec3> pixels, u32 side);

private:
    ReflectionFilter(rhi::Device& device, rhi::PipelineHandle pipeline);

    rhi::Device* m_device = nullptr; // nullptr once moved from
    rhi::PipelineHandle m_pipeline;
};

} // namespace kay::bake
