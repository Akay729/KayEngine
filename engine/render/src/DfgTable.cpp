// SPDX-License-Identifier: MIT
#include "kay/render/DfgTable.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

#include "kay/rhi/Texture.h"

namespace kay::render
{
namespace
{

// A and B of each entry, a row after the other, as parts of 65535.
constexpr std::array<u16, usize{2} * kDfgTableSide * kDfgTableSide> kTable = {
#include "DfgTable.inc"
};

[[nodiscard]] math::Vec2 entry(u32 column, u32 row)
{
    const usize index = 2 * (usize{row} * kDfgTableSide + column);
    return math::Vec2(static_cast<f32>(kTable[index]), static_cast<f32>(kTable[index + 1])) / 65535.0f;
}

} // namespace

math::Vec2 dfgAt(f32 nDotV, f32 perceptualRoughness)
{
    constexpr f32 kLast = static_cast<f32>(kDfgTableSide - 1);
    const f32 x = std::sqrt(std::clamp(nDotV, 0.0f, 1.0f)) * kLast;
    const f32 y = std::clamp(perceptualRoughness, 0.0f, 1.0f) * kLast;
    const u32 column = std::min(static_cast<u32>(x), kDfgTableSide - 2);
    const u32 row = std::min(static_cast<u32>(y), kDfgTableSide - 2);
    const f32 across = x - static_cast<f32>(column);
    const f32 down = y - static_cast<f32>(row);
    return glm::mix(glm::mix(entry(column, row), entry(column + 1, row), across),
                    glm::mix(entry(column, row + 1), entry(column + 1, row + 1), across), down);
}

rhi::TextureHandle createDfgTexture(rhi::Device& device)
{
    rhi::TextureDesc desc;
    desc.width = kDfgTableSide;
    desc.height = kDfgTableSide;
    desc.format = rhi::Format::Rg16Float;
    desc.debugName = "DFG table";
    const rhi::TextureHandle texture = device.createTexture(desc);
    if (!texture)
    {
        return {}; // createTexture has logged why
    }
    std::array<u16, kTable.size()> halves{};
    std::ranges::transform(kTable, halves.begin(),
                           [](u16 part) { return math::floatToHalf(static_cast<f32>(part) / 65535.0f); });
    if (!device.uploadTexture(texture, 0, std::as_bytes(std::span(halves))))
    {
        device.destroyTexture(texture);
        return {}; // uploadTexture has logged why
    }
    return texture;
}

} // namespace kay::render
