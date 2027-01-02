// SPDX-License-Identifier: MIT
// Private to render: where the history has what stands still, for the upscalers (shaders/taa.slang and
// shaders/fsr3/callbacks.slang).
#pragma once

#include <array>

#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/platform/Window.h"

namespace kay::render
{

// Three rows, of 4 numbers each, that take a point of this frame's clip space, with the jitter, to where the
// history has it if it stands still: u, v and w, with the texture coordinates (u, v) / w, +Y down, moved by
// the jitter of this frame, in pixels of an image of `size`, which the velocity does not count. The rows of u
// and v carry w, so the shader divides once. `previousClipFromClip`: UpscalerParams::previousClipFromClip.
[[nodiscard]] inline std::array<f32, 12> historyFromClip(const math::Mat4& previousClipFromClip,
                                                         math::Vec2 jitter, platform::Extent2D size)
{
    std::array<f32, 12> rows{};
    const math::Vec2 offset =
        math::Vec2(0.5f) + jitter / math::Vec2(static_cast<f32>(size.width), static_cast<f32>(size.height));
    for (u32 column = 0; column < 4; ++column)
    {
        const math::Vec4 previous = previousClipFromClip[static_cast<math::Mat4::length_type>(column)];
        rows[column] = 0.5f * previous.x + offset.x * previous.w;
        rows[4 + column] = -0.5f * previous.y + offset.y * previous.w;
        rows[8 + column] = previous.w;
    }
    return rows;
}

} // namespace kay::render
