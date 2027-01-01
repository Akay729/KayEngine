// SPDX-License-Identifier: MIT
#pragma once

// The reflection probes of a level: what one sees from a point of a room, in every direction, that kay-bake
// has drawn ahead for the surfaces that reflect it. Each has a box, the walls of the room, and lights what is
// inside.

#include <array>
#include <bit>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::assets
{

// The sides that the faces of a probe can have, in texels.
inline constexpr std::array<u32, 4> kReflectionSides = {128, 256, 512, 1024};
// The side of the faces of the last level: each has whole blocks of 4 x 4 texels, and a filter that is as
// wide as this needs no finer one.
inline constexpr u32 kReflectionLastSide = 8;
// Of a level: with the sides they start with, half a gigabyte.
inline constexpr u32 kMaxReflectionProbes = 256;

// The levels of the image of a probe: the first is a mirror, the last is for a roughness of 1, and the ones
// in between are equally far apart (reflectedLight in shaders/common/reflections.slang).
[[nodiscard]] constexpr u32 reflectionLevelCount(u32 side)
{
    return static_cast<u32>(std::bit_width(side / kReflectionLastSide));
}

struct ReflectionProbe
{
    math::Vec3 position{0.0f}; // where the image was drawn from, in the world
    // The box: what is inside takes its light from the image, which shows what is around the box.
    math::Vec3 center{0.0f};
    math::Vec3 halfSize{0.0f};
    math::Quat rotation = glm::identity<math::Quat>();
    f32 fade = 0.0f;      // meters outside the box over which it goes away
    f32 luminance = 0.0f; // the mean of the image over all the directions, in cd/m²
    u32 side = 0;         // of the faces, one of kReflectionSides
    // An image (CookedKind::Image) in PixelFormat::Bc6h, in cd/m², with reflectionLevelCount levels: the six
    // faces of a cubemap one under the other, as rhi::TextureDesc::cube wants them.
    Guid image;

    [[nodiscard]] bool operator==(const ReflectionProbe& other) const = default;
};

struct ReflectionProbes
{
    std::vector<ReflectionProbe> probes;

    [[nodiscard]] bool isEmpty() const { return probes.empty(); }
    [[nodiscard]] bool operator==(const ReflectionProbes& other) const = default;
};

// What makes no sense in the probes; empty when everything does. For whoever has them from a file.
[[nodiscard]] std::string findProblem(const ReflectionProbes& probes);

// What kay-cook has made of the probes of a level (CookedKind::Reflections). nullopt, after logging why with
// `name`, for a file that is damaged, or is something else.
[[nodiscard]] std::optional<ReflectionProbes> readCookedReflections(std::span<const std::byte> file,
                                                                    std::string_view name);
// Those of the level whose Guid is `level`, in `folder`, such as "content:/.cooked": empty when it has none.
[[nodiscard]] std::optional<ReflectionProbes>
openCookedReflections(const io::FileSystem& files, std::string_view folder, const Guid& level);

} // namespace kay::assets
