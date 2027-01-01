// SPDX-License-Identifier: MIT
// kay-package-check: loads everything that kay-cook has made, from a package or from the content folder, and
// says how long it takes. It links kay::io and kay::assets, and not kay::import: a game reads its content
// with nothing else.
//
//     kay-package-check build/release/bin/content.kpak [--runs N] [--threads N]
//
// Each run loads twice: with assets::loadCookedScene, where every job reads its own file and waits for it,
// and with io::AsyncReader, where one thread reads and the jobs decode. It exits with 1 when a file cannot be
// read.

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "kay/assets/CookedAssets.h"
#include "kay/assets/CookedFile.h"
#include "kay/assets/CookedIndex.h"
#include "kay/assets/Ktx2.h"
#include "kay/assets/LightProbes.h"
#include "kay/assets/Lightmaps.h"
#include "kay/assets/ReflectionProbes.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/io/AsyncReader.h"
#include "kay/io/FileSystem.h"

namespace
{

using kay::f64;
using kay::u32;
using kay::u64;
using kay::assets::CookedFileEntry;
using kay::assets::CookedIndex;
using kay::assets::CookedKind;
using kay::assets::CookedSource;

constexpr std::string_view kFolder = "content:/.cooked";
constexpr f64 kBytesPerMiB = 1024.0 * 1024.0;

// A number from 1 to 1000 after an option; 0 when it is not one.
[[nodiscard]] u32 readNumber(int argc, char** argv, int index)
{
    const std::string_view text = index < argc ? argv[index] : "";
    u32 number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    return error == std::errc{} && end == text.data() + text.size() && number <= 1000 ? number : 0;
}

[[nodiscard]] f64 median(std::vector<f64> values)
{
    std::ranges::sort(values);
    return values[values.size() / 2];
}

// The header of a level, and its hash: what is inside is up to kay::scene (readCookedLevel), which this
// program does not link.
[[nodiscard]] bool checkLevel(std::span<const std::byte> bytes, std::string_view path)
{
    return kay::assets::CookedReader::open(bytes, CookedKind::Level, path).has_value();
}

// Every asset, with the functions of kay::assets.
[[nodiscard]] bool loadAll(const kay::io::FileSystem& files, const CookedIndex& index, kay::JobSystem& jobs)
{
    return std::ranges::all_of(
        index.sources(),
        [&](const CookedSource& source)
        {
            if (source.kind == CookedKind::Level)
            {
                const std::string path =
                    std::format("{}/{}", kFolder, kay::assets::cookedFileName(source.guid, source.kind));
                const auto bytes = files.readFile(path);
                return bytes && checkLevel(*bytes, path);
            }
            return source.kind == CookedKind::Scene
                       ? kay::assets::loadCookedScene(files, kFolder, source.guid, &jobs).has_value()
                       : kay::assets::loadCookedImage(files, kFolder, source.guid).has_value();
        });
}

[[nodiscard]] bool decode(std::span<const std::byte> bytes, CookedKind kind, std::string_view path)
{
    switch (kind)
    {
        case CookedKind::Scene:
            return kay::assets::readCookedScene(bytes, path).has_value();
        case CookedKind::Mesh:
            return kay::assets::readCookedMesh(bytes, path).has_value();
        case CookedKind::Image:
            return kay::assets::readKtx2(bytes, path).has_value();
        case CookedKind::Collision:
            return kay::assets::readCookedCollision(bytes, path).has_value();
        case CookedKind::Level:
            return checkLevel(bytes, path);
        case CookedKind::Lightmaps:
            return kay::assets::readCookedLightmaps(bytes, path).has_value();
        case CookedKind::LightProbes:
            return kay::assets::readCookedLightProbes(bytes, path).has_value();
        case CookedKind::Reflections:
            return kay::assets::readCookedReflections(bytes, path).has_value();
    }
    return false;
}

// Every file, through the thread that reads.
[[nodiscard]] bool readAll(kay::io::AsyncReader& reader, const CookedIndex& index)
{
    bool complete = true;
    for (const CookedSource& source : index.sources())
    {
        for (const CookedFileEntry& file : source.files)
        {
            kay::io::ReadRequest request;
            request.path = std::format("{}/{}", kFolder, kay::assets::cookedFileName(file.guid, file.kind));
            request.decode = [path = request.path, kind = file.kind](std::span<const std::byte> bytes)
            {
                return decode(bytes, kind, path);
            };
            request.finished = [&complete](const kay::io::ReadResult& result)
            {
                complete = complete && result.succeeded;
            };
            reader.read(std::move(request));
        }
    }
    reader.waitForAll();
    return complete;
}

} // namespace

int main(int argc, char** argv)
{
    std::filesystem::path content;
    u32 runs = 1;
    kay::JobSystemDesc jobsDesc;
    bool good = true;
    for (int i = 1; i < argc; ++i)
    {
        const std::string_view argument = argv[i];
        if (argument == "--runs" || argument == "--threads")
        {
            const u32 number = readNumber(argc, argv, ++i);
            good = good && number > 0;
            (argument == "--runs" ? runs : jobsDesc.threadCount) = number;
        }
        else
        {
            good = good && content.empty();
            content = argument;
        }
    }
    if (!good || content.empty())
    {
        kay::logError("Usage: kay-package-check PACKAGE|CONTENT-FOLDER [--runs N] [--threads N]");
        return 2;
    }

    std::optional<kay::JobSystem> jobs = kay::JobSystem::create(jobsDesc);
    kay::io::FileSystem files;
    std::error_code error;
    if (!jobs || !(std::filesystem::is_directory(content, error) ? files.mount("content", content)
                                                                 : files.mountPackage("content", content)))
    {
        return 1; // logged
    }
    const std::optional<CookedIndex> index = CookedIndex::load(files, kFolder);
    if (!index || index->sources().empty())
    {
        kay::logError("There is nothing cooked in it");
        return 1;
    }

    // The scenes log a line each time they are loaded: the first is enough.
    const kay::LogLevel level = kay::logLevel();
    std::vector<f64> loadTimes;
    std::vector<f64> asyncTimes;
    std::vector<f64> diskSpeeds;
    kay::io::AsyncReaderStats stats;
    for (u32 run = 0; run < runs; ++run)
    {
        const kay::Stopwatch loadStopwatch;
        if (!loadAll(files, *index, *jobs))
        {
            return 1; // logged
        }
        loadTimes.push_back(loadStopwatch.elapsedMilliseconds());
        kay::setLogLevel(std::max(level, kay::LogLevel::Warn));

        const kay::Stopwatch asyncStopwatch;
        kay::io::AsyncReader reader(files, *jobs);
        if (!readAll(reader, *index))
        {
            return 1; // logged
        }
        asyncTimes.push_back(asyncStopwatch.elapsedMilliseconds());
        stats = reader.stats();
        diskSpeeds.push_back(static_cast<f64>(stats.storedBytes) / kBytesPerMiB /
                             (static_cast<f64>(stats.readNanoseconds) * 1e-9));
    }
    kay::setLogLevel(level);
    const f64 storedMiB = static_cast<f64>(stats.storedBytes) / kBytesPerMiB;
    kay::logInfo("{} files, {:.1f} MiB on the disk, {:.1f} MiB unpacked; {} threads, medians of {} runs",
                 stats.filesRead, storedMiB, static_cast<f64>(stats.bytes) / kBytesPerMiB,
                 jobs->threadCount(), runs);
    kay::logInfo("Every job reads its file: {:.1f} ms, {:.0f} MiB/s", median(loadTimes),
                 storedMiB / median(loadTimes) * 1000.0);
    kay::logInfo("One thread reads, the jobs decode: {:.1f} ms, {:.0f} MiB/s; the thread alone {:.0f} MiB/s",
                 median(asyncTimes), storedMiB / median(asyncTimes) * 1000.0, median(diskSpeeds));
    return 0;
}
