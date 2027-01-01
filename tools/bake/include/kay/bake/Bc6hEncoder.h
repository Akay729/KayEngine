// SPDX-License-Identifier: MIT
#pragma once

// Compresses the light of the lightmaps on the GPU, into the BC6H format
// (tools/bake/shaders/bc6h_encoder.slang).

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/rhi/Buffer.h"
#include "kay/rhi/Pipeline.h"

namespace kay::rhi
{
class Device;
} // namespace kay::rhi

namespace kay::bake
{

// All the modes of the format: bit m is the mode m + 1.
inline constexpr u32 kAllBc6hModes = (1u << 14) - 1u;

struct Bc6hImage
{
    // rhi::Format::Bc6hUfloat: 16 bytes for each 4 x 4 pixels, row by row.
    std::vector<std::byte> blocks;
    // The pixels as the GPU reads them from the blocks: what the compression has left of the image.
    std::vector<math::Vec3> decoded;
};

// Destroyed before the Device.
class Bc6hEncoder
{
public:
    // `shader` is the SPIR-V of the encoder (bin/shaders/bc6h_encoder.spv). nullopt, after logging why, when
    // the GPU cannot run it.
    [[nodiscard]] static std::optional<Bc6hEncoder> create(rhi::Device& device,
                                                           std::span<const std::byte> shader);
    ~Bc6hEncoder();
    Bc6hEncoder(Bc6hEncoder&& other) noexcept;
    Bc6hEncoder& operator=(Bc6hEncoder&& other) noexcept;
    Bc6hEncoder(const Bc6hEncoder&) = delete;
    Bc6hEncoder& operator=(const Bc6hEncoder&) = delete;

    // `pixels` are linear colors, row by row; what is negative becomes 0, and what is over 65504 that. The
    // sides are multiples of 4. Waits for the GPU, which works a fraction of a second at a time: not while
    // commands are recorded. With fewer `modes` the quality goes down: for the tests, which try each of them.
    // nullopt, after logging why, when there is no memory for it or the GPU fails.
    [[nodiscard]] std::optional<Bc6hImage> encode(std::span<const math::Vec3> pixels, u32 width, u32 height,
                                                  u32 modes = kAllBc6hModes);

private:
    Bc6hEncoder(rhi::Device& device, rhi::PipelineHandle pipeline);

    rhi::Device* m_device = nullptr; // nullptr once moved from
    rhi::PipelineHandle m_pipeline;
};

} // namespace kay::bake
