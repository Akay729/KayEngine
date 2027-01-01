// SPDX-License-Identifier: MIT
#include "BakeCommand.h"

#include <cstddef>
#include <format>
#include <system_error>
#include <utility>
#include <vector>

#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedIndex.h"
#include "kay/bake/LevelBaker.h"
#include "kay/core/File.h"
#include "kay/core/Hash.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/Time.h"
#include "kay/import/LightmapFile.h"
#include "kay/io/FileSystem.h"
#include "kay/io/Serialize.h"
#include "kay/render/GpuAssets.h"
#include "kay/rhi/Device.h"
#include "kay/scene/Level.h"

namespace kay::bake
{
namespace
{

// Goes up when the same level gives another light: then the lightmaps are not up to date any more.
constexpr u32 kBakeVersion = 3;
constexpr f64 kSecondsBetweenReports = 10.0;
constexpr f64 kSecondsBetweenCalls = 0.25; // of BakeOptions::onProgress
constexpr f64 kBackgroundStep = 0.025;     // LevelBakerDesc::stepSeconds with BakeOptions::background

constexpr std::string_view kCooked = "content:/.cooked";

// A level as kay-cook has made it, and what its light comes from.
struct CookedLevel
{
    scene::Level level;
    Hash128 key; // of the level and of its models
};

// Whether the source of the level says what the cooked one does.
[[nodiscard]] bool isSameAsSource(const io::FileSystem& files, const scene::Level& cooked,
                                  const std::string& path)
{
    const std::optional<std::string> text = files.readText(std::format("content:/{}", path));
    const std::optional<scene::Level> source = text ? scene::levelFromText(*text, path) : std::nullopt;
    if (source && *source != cooked)
    {
        logError("{} has changed since kay-cook was run: run it again first", path);
        return false;
    }
    return source.has_value(); // without one, the log says why
}

[[nodiscard]] std::optional<CookedLevel> openLevel(const io::FileSystem& files, const std::string& path)
{
    const std::optional<assets::CookedIndex> index = assets::CookedIndex::load(files, kCooked);
    if (!index)
    {
        return std::nullopt; // logged
    }
    const assets::CookedSource* const source = index->find(path);
    if (source == nullptr || source->kind != assets::CookedKind::Level)
    {
        logError("{} is not a level that kay-cook has cooked", path);
        return std::nullopt;
    }
    std::optional<scene::Level> level = scene::openCookedLevel(files, kCooked, source->guid);
    if (!level || !isSameAsSource(files, *level, path))
    {
        return std::nullopt; // logged
    }
    Hasher hasher;
    hasher.addBytes(io::toBinary(*level));
    for (const scene::LevelModel& model : level->models)
    {
        const assets::CookedSource* const cooked = index->find(model.path);
        hasher.add(cooked != nullptr ? cooked->key : Hash128{});
    }
    return CookedLevel{std::move(*level), hasher.finish()};
}

[[nodiscard]] Hash128 bakeKey(const CookedLevel& level, const BakeOptions& options)
{
    Hasher hasher;
    hasher.add("lightmaps");
    hasher.add(kBakeVersion);
    hasher.add(level.key);
    hasher.add(options.samples);
    hasher.add(options.light.bounces);
    hasher.add(options.light.sureBounces);
    hasher.add(options.light.sky.x);
    hasher.add(options.light.sky.y);
    hasher.add(options.light.sky.z);
    hasher.add(options.light.emissiveScale);
    hasher.add(options.light.seed);
    return hasher.finish();
}

[[nodiscard]] std::optional<rhi::Device> createDevice()
{
    rhi::DeviceDesc desc;
    desc.applicationName = "kay-bake";
    desc.rayQueries = true;
    std::optional<rhi::Device> device = rhi::Device::create(desc);
    if (device && !device->rayQueriesSupported())
    {
        logError("{} has no ray queries, which the path tracer needs. With the driver RADV of an AMD GPU, "
                 "RADV_EXPERIMENTAL=emulate_rt gives them to one that has no hardware for them",
                 device->gpuInfo().name);
        device.reset();
    }
    return device;
}

// Goes on to the end, and tells how it goes from time to time.
[[nodiscard]] bool run(LevelBaker& baker, const std::function<void(f32, f64)>& onProgress)
{
    const Stopwatch stopwatch;
    f64 nextReport = kSecondsBetweenReports;
    f64 nextCall = 0.0;
    f32 told = 0.0f;
    while (!baker.isDone())
    {
        if (!baker.step())
        {
            return false; // logged
        }
        const f64 seconds = stopwatch.elapsedSeconds();
        const LevelBakerProgress progress = baker.progress();
        if (progress.done <= 0.0f)
        {
            continue;
        }
        const f64 secondsLeft = seconds * (1.0 / static_cast<f64>(progress.done) - 1.0);
        if (onProgress && told < 1.0f && (seconds >= nextCall || progress.done >= 1.0f))
        {
            nextCall = seconds + kSecondsBetweenCalls;
            told = progress.done;
            onProgress(progress.done, secondsLeft);
        }
        if (seconds >= nextReport && !baker.isDone())
        {
            nextReport = seconds + kSecondsBetweenReports;
            const std::string where =
                progress.page < progress.pageCount
                    ? std::format("Page {} of {}", progress.page + 1, progress.pageCount)
                    : std::string("The light probes");
            logInfo("{}, {:.0f}%: about {:.0f} s to go", where, 100.0f * progress.done, secondsLeft);
        }
    }
    return true;
}

} // namespace

std::optional<BakeReport> bakeLevel(const BakeOptions& options, JobSystem& jobs)
{
    if (!options.level.ends_with(scene::kLevelFileSuffix))
    {
        logError("{} is not a level: the name of one ends with {}", options.level, scene::kLevelFileSuffix);
        return std::nullopt;
    }
    io::FileSystem files;
    if (!files.mount("content", options.contentFolder))
    {
        return std::nullopt; // logged
    }
    const std::optional<CookedLevel> cooked = openLevel(files, options.level);
    if (!cooked)
    {
        return std::nullopt; // logged
    }
    const std::optional<std::filesystem::path> path =
        files.nativePath(std::format("content:/{}", import::lightmapFilePath(options.level)));
    if (!path)
    {
        return std::nullopt; // logged
    }
    const Hash128 key = bakeKey(*cooked, options);
    BakeReport report;
    std::error_code error;
    if (!options.force && std::filesystem::exists(*path, error) && import::readLightmapFileKey(*path) == key)
    {
        report.upToDate = true;
        return report;
    }

    std::optional<assets::CookedScene> parts =
        scene::openLevelParts(files, kCooked, cooked->level, options.level);
    const std::optional<assets::SceneAsset> asset =
        parts ? assets::loadCookedParts(files, kCooked, std::move(*parts), options.level, &jobs)
              : std::nullopt;
    const std::optional<std::vector<std::byte>> pathTracer =
        readBinaryFile(options.shaderFolder / "path_tracer.spv");
    const std::optional<std::vector<std::byte>> encoder =
        readBinaryFile(options.shaderFolder / "bc6h_encoder.spv");
    std::optional<rhi::Device> device = asset && pathTracer && encoder ? createDevice() : std::nullopt;
    if (!device)
    {
        return std::nullopt; // logged
    }
    render::GpuAssetsDesc assetsDesc;
    assetsDesc.rayGeometry = true;
    render::GpuAssets gpuAssets(*device, assetsDesc);
    const std::optional<u32> firstMesh = gpuAssets.addAsset(*asset);
    if (!firstMesh)
    {
        return std::nullopt; // logged
    }
    LevelBakerDesc desc;
    desc.pathTracer = *pathTracer;
    desc.encoder = *encoder;
    desc.samples = options.samples;
    desc.light = options.light;
    if (options.background)
    {
        desc.stepSeconds = kBackgroundStep;
    }
    std::optional<LevelBaker> baker =
        LevelBaker::create(*device, gpuAssets, *firstMesh, cooked->level, *asset, desc, jobs);
    if (!baker)
    {
        return std::nullopt; // logged
    }
    const LevelBakerProgress whole = baker->progress();
    logInfo("{} on {}: {} objects, {} pages, {:.2f} million texels, {} samples each, {} light probes",
            options.level, device->gpuInfo().name, whole.objects, whole.pageCount,
            static_cast<f64>(whole.texels) / 1e6, options.samples, whole.probes);
    if (!run(*baker, options.onProgress))
    {
        return std::nullopt; // logged
    }
    import::BakedLightmaps lightmaps = baker->takeResult();
    lightmaps.key = key;
    if (!import::writeLightmapFile(*path, lightmaps, jobs))
    {
        return std::nullopt; // logged
    }
    report.objects = whole.objects;
    report.pages = whole.pageCount;
    report.texels = whole.texels;
    report.probes = whole.probes;
    return report;
}

std::string progressLine(f32 done, f64 secondsLeft)
{
    return std::format("progress {:.4f} {:.1f}\n", done, secondsLeft);
}

} // namespace kay::bake
