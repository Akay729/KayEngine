// SPDX-License-Identifier: MIT
#include "kay/assets/ReflectionProbes.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "kay/assets/CookedFile.h"
#include "kay/assets/CookedRecords.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/io/FileSystem.h"

namespace kay::assets
{
namespace
{

[[nodiscard]] bool isFinite(const math::Vec3& v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

} // namespace

std::string findProblem(const ReflectionProbes& probes)
{
    if (probes.probes.size() > kMaxReflectionProbes)
    {
        return std::format("there are {} reflection probes, more than {}", probes.probes.size(),
                           kMaxReflectionProbes);
    }
    for (usize i = 0; i < probes.probes.size(); ++i)
    {
        const ReflectionProbe& probe = probes.probes[i];
        if (std::ranges::find(kReflectionSides, probe.side) == kReflectionSides.end())
        {
            return std::format("the faces of the reflection probe {} have {} texels on a side", i,
                               probe.side);
        }
        const math::Vec3& size = probe.halfSize;
        if (!isFinite(probe.position) || !isFinite(probe.center) || !isFinite(size) ||
            !(std::min({size.x, size.y, size.z}) > 0.0f))
        {
            return std::format("the box of the reflection probe {} has no size", i);
        }
        if (!(std::abs(glm::length(probe.rotation) - 1.0f) < 0.01f))
        {
            return std::format("the box of the reflection probe {} is not turned in any way", i);
        }
        if (!std::isfinite(probe.fade) || probe.fade < 0.0f || !std::isfinite(probe.luminance) ||
            probe.luminance < 0.0f)
        {
            return std::format("the reflection probe {} has numbers that mean nothing", i);
        }
    }
    return {};
}

std::optional<ReflectionProbes> readCookedReflections(std::span<const std::byte> file, std::string_view name)
{
    const std::optional<CookedReader> reader = CookedReader::open(file, CookedKind::Reflections, name);
    if (!reader)
    {
        return std::nullopt; // logged
    }
    const auto records =
        reader->records<CookedReflectionProbe>(static_cast<u32>(CookedReflectionsSection::Probes));
    ReflectionProbes probes;
    for (const CookedReflectionProbe& record : records.value_or(std::vector<CookedReflectionProbe>{}))
    {
        ReflectionProbe& probe = probes.probes.emplace_back();
        probe.position = {record.position[0], record.position[1], record.position[2]};
        probe.center = {record.center[0], record.center[1], record.center[2]};
        probe.halfSize = {record.halfSize[0], record.halfSize[1], record.halfSize[2]};
        probe.rotation =
            math::Quat(record.rotation[3], record.rotation[0], record.rotation[1], record.rotation[2]);
        probe.fade = record.fade;
        probe.luminance = record.luminance;
        probe.side = record.side;
        probe.image = record.image;
    }
    const std::string problem = records ? findProblem(probes) : "its probes are missing";
    if (!problem.empty())
    {
        logError("Cannot read {}: {}. kay-cook --force makes it again", name, problem);
        return std::nullopt;
    }
    return probes;
}

std::optional<ReflectionProbes> openCookedReflections(const io::FileSystem& files, std::string_view folder,
                                                      const Guid& level)
{
    KAY_PROFILE_ZONE("Open cooked reflections");
    const std::string path =
        std::format("{}/{}", folder, cookedFileName(cookedReflectionsGuid(level), CookedKind::Reflections));
    if (!files.info(path))
    {
        return ReflectionProbes{}; // nobody has run kay-bake for it
    }
    const std::optional<std::vector<std::byte>> file = files.readFile(path);
    return file ? readCookedReflections(*file, path) : std::nullopt; // both have logged why
}

} // namespace kay::assets
