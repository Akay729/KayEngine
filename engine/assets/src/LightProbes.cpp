// SPDX-License-Identifier: MIT
#include "kay/assets/LightProbes.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

#include "kay/assets/CookedFile.h"
#include "kay/assets/CookedRecords.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/io/FileSystem.h"

namespace kay::assets
{
namespace
{

constexpr f32 kMaxHalf = 65504.0f;

// Also false for a NaN.
[[nodiscard]] bool isBox(const LightProbeGrid& grid)
{
    bool isBox = true;
    for (int axis = 0; axis < 3; ++axis)
    {
        isBox = isBox && std::isfinite(grid.min[axis]) && std::isfinite(grid.max[axis]) &&
                grid.min[axis] < grid.max[axis];
    }
    return isBox;
}

} // namespace

math::SphericalHarmonics LightProbe::illuminance() const
{
    math::SphericalHarmonics result;
    for (usize i = 0; i < math::kHarmonicCount; ++i)
    {
        result.coefficients[i] = {math::halfToFloat(light[3 * i]), math::halfToFloat(light[3 * i + 1]),
                                  math::halfToFloat(light[3 * i + 2])};
    }
    return result;
}

void LightProbe::setIlluminance(const math::SphericalHarmonics& illuminance)
{
    f32 largest = 0.0f;
    for (const math::Vec3& color : illuminance.coefficients)
    {
        largest = std::max({largest, std::abs(color.x), std::abs(color.y), std::abs(color.z)});
    }
    const f32 scale = largest > kMaxHalf ? kMaxHalf / largest : 1.0f;
    for (usize i = 0; i < math::kHarmonicCount; ++i)
    {
        for (int channel = 0; channel < 3; ++channel)
        {
            light[3 * i + static_cast<usize>(channel)] =
                math::floatToHalf(illuminance.coefficients[i][channel] * scale);
        }
    }
}

math::Vec3 LightProbeGrid::step() const
{
    return (max - min) /
           math::Vec3(static_cast<f32>(counts[0]), static_cast<f32>(counts[1]), static_cast<f32>(counts[2]));
}

math::Vec3 LightProbeGrid::positionOf(u32 x, u32 y, u32 z) const
{
    return min + step() * (math::Vec3(static_cast<f32>(x), static_cast<f32>(y), static_cast<f32>(z)) + 0.5f);
}

std::string findProblem(const LightProbes& probes)
{
    u64 first = 0;
    for (usize i = 0; i < probes.grids.size(); ++i)
    {
        const LightProbeGrid& grid = probes.grids[i];
        if (!isBox(grid) || !std::isfinite(grid.range) || !(grid.range > 0.0f))
        {
            return std::format("the grid of probes {} has no size", i);
        }
        u64 count = 1;
        for (const u32 side : grid.counts)
        {
            count = std::min<u64>(count * side, kMaxLightProbes + 1u); // without going past 64 bits
        }
        if (count == 0 || grid.first != first || first + count > probes.probes.size())
        {
            return std::format("the grid {} does not have its probes", i);
        }
        first += count;
    }
    if (first != probes.probes.size() || first > kMaxLightProbes)
    {
        return std::format("there are {} probes, {} of them in a grid", probes.probes.size(), first);
    }
    return {};
}

std::optional<LightProbes> readCookedLightProbes(std::span<const std::byte> file, std::string_view name)
{
    const std::optional<CookedReader> reader = CookedReader::open(file, CookedKind::LightProbes, name);
    if (!reader)
    {
        return std::nullopt; // logged
    }
    const auto grids =
        reader->records<CookedLightProbeGrid>(static_cast<u32>(CookedLightProbesSection::Grids));
    auto records = reader->records<LightProbe>(static_cast<u32>(CookedLightProbesSection::Probes));
    LightProbes probes;
    for (const CookedLightProbeGrid& grid : grids.value_or(std::vector<CookedLightProbeGrid>{}))
    {
        LightProbeGrid& added = probes.grids.emplace_back();
        added.min = {grid.min[0], grid.min[1], grid.min[2]};
        added.max = {grid.max[0], grid.max[1], grid.max[2]};
        added.counts = grid.counts;
        added.first = grid.first;
        added.range = grid.range;
    }
    if (records)
    {
        probes.probes = std::move(*records);
    }
    const std::string problem = grids && records ? findProblem(probes) : "its probes are missing";
    if (!problem.empty())
    {
        logError("Cannot read {}: {}. kay-cook --force makes it again", name, problem);
        return std::nullopt;
    }
    return probes;
}

std::optional<LightProbes> openCookedLightProbes(const io::FileSystem& files, std::string_view folder,
                                                 const Guid& level)
{
    KAY_PROFILE_ZONE("Open cooked light probes");
    const std::string path =
        std::format("{}/{}", folder, cookedFileName(cookedLightProbesGuid(level), CookedKind::LightProbes));
    if (!files.info(path))
    {
        return LightProbes{}; // nobody has run kay-bake for it
    }
    const std::optional<std::vector<std::byte>> file = files.readFile(path);
    return file ? readCookedLightProbes(*file, path) : std::nullopt; // both have logged why
}

} // namespace kay::assets
