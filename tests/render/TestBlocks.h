// SPDX-License-Identifier: MIT
// Compressed images of even colors for the tests: what kay-bake makes, without a GPU to encode it.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <memory>

#include "kay/assets/Image.h"
#include "kay/assets/ReflectionProbes.h"
#include "kay/core/Types.h"
#include "kay/math/Cubemap.h"
#include "kay/math/Math.h"

namespace kay::tests
{

// The bits of a block of 16 bytes, from the lowest.
class BlockBits
{
public:
    void put(u32 value, u32 count)
    {
        for (u32 bit = 0; bit < count; ++bit, ++m_next)
        {
            if ((value >> bit & 1u) != 0)
            {
                m_bytes[m_next / 8] |= std::byte{1} << (m_next % 8);
            }
        }
    }
    [[nodiscard]] const std::array<std::byte, 16>& bytes() const { return m_bytes; }

private:
    std::array<std::byte, 16> m_bytes{};
    u32 m_next = 0;
};

// A block of 4 x 4 texels of BC6H, all of `color` but for the rounding: the mode with two colors of 10 bits a
// channel, of which every texel takes the first.
[[nodiscard]] inline std::array<std::byte, 16> lightBlock(const math::Vec3& color)
{
    BlockBits block;
    block.put(3, 5);
    for (int channel = 0; channel < 3; ++channel)
    {
        u32 best = 0;
        f32 bestError = 1e30f;
        for (u32 value = 0; value < 1024; ++value)
        {
            const u32 wide = value == 0 ? 0 : (value == 1023 ? 0xFFFFu : ((value << 16) + 0x8000) >> 10);
            const f32 decoded = math::halfToFloat(static_cast<u16>(wide * 31 >> 6));
            const f32 error = std::abs(decoded - color[channel]);
            if (error < bestError)
            {
                best = value;
                bestError = error;
            }
        }
        block.put(best, 10);
    }
    return block.bytes();
}

// One of BC7 with the vector `direction`, each axis from -1 to 1: the mode with two colors of 7 bits a
// channel and one more for all of them.
[[nodiscard]] inline std::array<std::byte, 16> directionBlock(const math::Vec3& direction)
{
    BlockBits block;
    block.put(1u << 6, 7);
    for (int channel = 0; channel < 3; ++channel)
    {
        const f32 byte = (direction[channel] * 0.5f + 0.5f) * 255.0f;
        block.put(static_cast<u32>(std::min(std::lround(byte / 2.0f), 127L)), 7);
        block.put(0, 7);
    }
    return block.bytes();
}

// The image of a reflection probe that sees `color`, in cd/m², in every direction.
[[nodiscard]] inline std::shared_ptr<assets::Image> evenReflection(const math::Vec3& color, u32 side = 128)
{
    auto image = std::make_shared<assets::Image>();
    image->width = side;
    image->height = side * math::kCubeFaceCount;
    image->format = assets::PixelFormat::Bc6h;
    image->colorSpace = assets::ColorSpace::Linear;
    image->levels =
        assets::imageLevels(image->format, image->width, image->height, assets::reflectionLevelCount(side));
    image->pixels.resize(image->levels.back().offset + image->levels.back().size);
    const std::array<std::byte, 16> block = lightBlock(color);
    for (usize offset = 0; offset < image->pixels.size(); offset += block.size())
    {
        std::memcpy(image->pixels.data() + offset, block.data(), block.size());
    }
    return image;
}

} // namespace kay::tests
