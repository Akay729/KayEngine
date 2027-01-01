// SPDX-License-Identifier: MIT
#pragma once

// The light probes of a level: the light that kay-bake has computed ahead in many points of its space, for
// what moves, which has no lightmap. scene::ProbeLight mixes those around an object.

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Guid.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"
#include "kay/math/SphericalHarmonics.h"

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::assets
{

// How far what is around a probe is, in 26 directions: the center, the middle of each edge and the corners of
// the faces of a cube around it. The place of the direction (x, y, z), each -1, 0 or 1; (0, 0, 0), in the
// middle, is no direction.
inline constexpr usize kProbeDirectionCount = 27;
[[nodiscard]] constexpr usize probeDirection(int x, int y, int z)
{
    return static_cast<usize>((x + 1) + 3 * (y + 1) + 9 * (z + 1));
}

// As it is in the files.
struct LightProbe
{
    // The illuminance of a surface that faces each direction, in lux, with the light that the lightmaps have
    // (LightmapPage::light): math::SphericalHarmonics as half floats, a color after the other.
    std::array<u16, 3 * math::kHarmonicCount> light{};
    // The first surface that is met going toward each probeDirection: along the axis on which the way is
    // longest, in parts of LightProbeGrid::range, 255 for what is as far or farther.
    std::array<u8, kProbeDirectionCount> distances{};
    u8 isInside = 0; // 1: inside a wall or something else, where its light means nothing

    [[nodiscard]] math::SphericalHarmonics illuminance() const;
    // Less bright, but of the same color, when it is more than the format holds.
    void setIlluminance(const math::SphericalHarmonics& illuminance);

    [[nodiscard]] bool operator==(const LightProbe& other) const = default;
};
static_assert(sizeof(LightProbe) == 82, "LightProbe must have no padding: the files have its bytes");

// The probes of a box: each in the middle of its part, when the box is cut in equal parts along each axis.
struct LightProbeGrid
{
    math::Vec3 min{0.0f}; // meters
    math::Vec3 max{0.0f};
    std::array<u32, 3> counts{}; // along x, y and z
    u32 first = 0;               // into LightProbes::probes: x goes first, then y, then z
    f32 range = 0.0f;            // meters: LightProbe::distances

    [[nodiscard]] u32 count() const { return counts[0] * counts[1] * counts[2]; }
    [[nodiscard]] math::Vec3 step() const; // from one probe to the next
    [[nodiscard]] math::Vec3 positionOf(u32 x, u32 y, u32 z) const;

    [[nodiscard]] bool operator==(const LightProbeGrid& other) const = default;
};
static_assert(sizeof(LightProbeGrid) == 44, "LightProbeGrid must have no padding: its bytes are hashed");

inline constexpr u32 kMaxLightProbes = 1u << 20; // of a level: 82 MiB

struct LightProbes
{
    std::vector<LightProbeGrid> grids;
    std::vector<LightProbe> probes; // those of the first grid, then those of the second...

    [[nodiscard]] bool isEmpty() const { return probes.empty(); }
    [[nodiscard]] bool operator==(const LightProbes& other) const = default;
};

// What makes no sense in the grids; empty when everything does. For whoever has them from a file.
[[nodiscard]] std::string findProblem(const LightProbes& probes);

// What kay-cook has made of the probes of a level (CookedKind::LightProbes). nullopt, after logging why with
// `name`, for a file that is damaged, or is something else.
[[nodiscard]] std::optional<LightProbes> readCookedLightProbes(std::span<const std::byte> file,
                                                               std::string_view name);
// Those of the level whose Guid is `level`, in `folder`, such as "content:/.cooked": empty when it has none.
[[nodiscard]] std::optional<LightProbes> openCookedLightProbes(const io::FileSystem& files,
                                                               std::string_view folder, const Guid& level);

} // namespace kay::assets
