// SPDX-License-Identifier: MIT
// kay-bake: computes the lightmaps of a level, and writes them beside it. See BakeCommand.h for what it
// needs, and Docs/Moduli/bake.md for how to use it.

#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "BakeCommand.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/core/Version.h"
#include "kay/platform/Platform.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u32;
using kay::usize;

constexpr u32 kMaxSamples = 65536;

constexpr std::string_view kUsage =
    "Usage: kay-bake CONTENT LEVEL [options]\n"
    "Computes the light that bounces between the still objects of a level, and writes it beside the level:\n"
    "levels/room.lightmaps for levels/room.level.json. What moves gets the same light, from probes in the\n"
    "space of the level. LEVEL is a path inside the folder CONTENT, which kay-cook has cooked; run\n"
    "kay-cook again afterwards, to put the light in the game.\n"
    "It needs a GPU with ray queries, and takes from minutes to hours.\n"
    "\n"
    "  --samples N    the samples of each texel, from 1 to 65536 (default: 256, which leave a few faint\n"
    "                 spots: use 1024 for the lightmaps of a game). Four times as many take four times as\n"
    "                 long, and halve the noise\n"
    "  --bounces N    the surfaces that the light meets at most, from 1 to 64 (default: 64)\n"
    "  --sky R,G,B    the light outside, in cd/m2, for what comes in through the windows (default: 0,0,0)\n"
    "  --emissive N   how much light the emissive surfaces give, next to what their materials say, as the\n"
    "                 variable r.emissiveScale of the game (default: 1)\n"
    "  --seed N       another number gives another noise (default: 1)\n"
    "  --force        compute them again, also when nothing has changed\n"
    "  --background   leave the GPU to the other programs more often: it takes longer\n"
    "  --progress     write how it goes for a program that reads it, a few lines a second: \"progress\", "
    "the\n"
    "                 part that is done, from 0 to 1, and about how many seconds are left\n"
    "  --threads N    the threads to use, from 1 to 256 (default: one for each hardware thread)\n"
    "  --version      print the version and exit\n"
    "  --help         print this text and exit\n"
    "\n"
    "It exits with 0 when the lightmaps are there, 1 when they cannot be computed, 2 when it is not used "
    "like\n"
    "this.\n";

struct Options
{
    kay::bake::BakeOptions bake;
    u32 threads = 0;
    bool showVersion = false;
    bool showHelp = false;
};

// Prints what is wrong with the command line.
std::nullopt_t misused(std::string_view what, std::string_view argument)
{
    std::fprintf(stderr, "kay-bake: %.*s '%.*s'\n\n%.*s", static_cast<int>(what.size()), what.data(),
                 static_cast<int>(argument.size()), argument.data(), static_cast<int>(kUsage.size()),
                 kUsage.data());
    return std::nullopt;
}

// The whole of `text` as a number from `min` to `max`.
template <typename T>
[[nodiscard]] bool parseNumber(std::string_view text, T min, T max, T& number)
{
    T value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size() || !(value >= min && value <= max))
    {
        return false;
    }
    number = value;
    return true;
}

[[nodiscard]] bool parseColor(std::string_view text, kay::math::Vec3& color)
{
    constexpr f32 kBrightest = 1e6f;
    for (int channel = 0; channel < 3; ++channel)
    {
        const usize comma = text.find(',');
        if ((comma == std::string_view::npos) != (channel == 2) ||
            !parseNumber(text.substr(0, comma), 0.0f, kBrightest, color[channel]))
        {
            return false;
        }
        text.remove_prefix(comma != std::string_view::npos ? comma + 1 : text.size());
    }
    return true;
}

[[nodiscard]] std::optional<Options> parseOptions(int argc, char** argv)
{
    Options options;
    std::vector<std::string_view> paths;
    for (int i = 1; i < argc; ++i)
    {
        const std::string_view argument = argv[i];
        if (argument == "--force")
        {
            options.bake.force = true;
            continue;
        }
        if (argument == "--background")
        {
            options.bake.background = true;
            continue;
        }
        if (argument == "--progress")
        {
            options.bake.onProgress = [](f32 done, f64 secondsLeft)
            {
                const std::string line = kay::bake::progressLine(done, secondsLeft);
                std::fwrite(line.data(), 1, line.size(), stdout);
                std::fflush(stdout); // a pipe would keep it
            };
            continue;
        }
        if (argument == "--version")
        {
            options.showVersion = true;
            continue;
        }
        if (argument == "--help")
        {
            options.showHelp = true;
            continue;
        }
        if (!argument.starts_with("-"))
        {
            paths.push_back(argument);
            continue;
        }
        const std::string_view value = i + 1 < argc ? argv[++i] : "";
        kay::bake::PathTracerSettings& light = options.bake.light;
        bool good = false;
        if (argument == "--samples")
        {
            good = parseNumber(value, 1u, kMaxSamples, options.bake.samples);
        }
        else if (argument == "--bounces")
        {
            good = parseNumber(value, 1u, kay::bake::PathTracerSettings::kMaxBounces, light.bounces);
        }
        else if (argument == "--sky")
        {
            good = parseColor(value, light.sky);
        }
        else if (argument == "--emissive")
        {
            good = parseNumber(value, 0.0f, 1000.0f, light.emissiveScale);
        }
        else if (argument == "--seed")
        {
            good = parseNumber(value, 0u, ~0u, light.seed);
        }
        else if (argument == "--threads")
        {
            good = parseNumber(value, 1u, 256u, options.threads);
        }
        else
        {
            return misused("unknown option", argument);
        }
        if (!good)
        {
            return misused(std::format("{} cannot be", argument), value);
        }
    }
    if (!options.showVersion && !options.showHelp && paths.size() != 2)
    {
        return misused("it wants a folder and a level, not", paths.empty() ? "nothing" : paths.back());
    }
    if (paths.size() == 2)
    {
        options.bake.contentFolder = paths[0];
        options.bake.level = paths[1];
    }
    return options;
}

} // namespace

int main(int argc, char** argv)
{
    std::optional<Options> options = parseOptions(argc, argv);
    if (!options)
    {
        return 2;
    }
    if (options->showHelp)
    {
        std::fwrite(kUsage.data(), 1, kUsage.size(), stdout);
        return 0;
    }
    if (options->showVersion)
    {
        std::puts(std::format("kay-bake {} ({})", kay::versionString(), kay::buildCommit()).c_str());
        return 0;
    }
    const kay::Stopwatch stopwatch;
    kay::platform::PlatformDesc platformDesc;
    platformDesc.appName = "KayEngine Baker";
    platformDesc.appIdentifier = "kayengine.baker";
    platformDesc.videoDriver = "offscreen"; // it has no window
    platformDesc.endsThroughEvents = false;
    const std::optional<kay::platform::Platform> platform = kay::platform::Platform::create(platformDesc);
    kay::JobSystemDesc jobsDesc;
    jobsDesc.threadCount = options->threads;
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create(jobsDesc);
    if (!platform || !jobs)
    {
        return 1; // logged
    }
    options->bake.shaderFolder = platform->basePath() / "shaders";
    const std::optional<kay::bake::BakeReport> report = kay::bake::bakeLevel(options->bake, *jobs);
    if (!report)
    {
        return 1; // logged
    }
    if (report->upToDate)
    {
        kay::logInfo("The lightmaps of {} are up to date", options->bake.level);
    }
    else
    {
        kay::logInfo("The lightmaps of {}: {} objects in {} pages, {} light probes and {} reflection "
                     "probes, in {:.0f} s. Run kay-cook to put them in the game",
                     options->bake.level, report->objects, report->pages, report->probes, report->reflections,
                     stopwatch.elapsedSeconds());
    }
    return 0;
}
