// SPDX-License-Identifier: MIT
// kay-cook: turns the sources of a content folder (glTF, PNG, JPEG) into the files that the engine reads. See
// Cooker.h for what it makes, and Docs/Moduli/cook.md for how to use it.

#include <charconv>
#include <cstdio>
#include <filesystem>
#include <format>
#include <optional>
#include <string_view>
#include <system_error>
#include <vector>

#include "Cooker.h"
#include "LevelImporter.h"
#include "kay/assets/CookedIndex.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/core/Version.h"
#include "kay/physics/PhysicsLibrary.h"

namespace
{

using kay::f64;
using kay::u32;

constexpr std::string_view kUsage =
    "Usage: kay-cook CONTENT [COOKED] [options]\n"
    "       kay-cook import-level CONTENT SCENE [LEVEL] [--force]\n"
    "Turns the glTF scenes and the images of the folder CONTENT into the files that the engine reads, in "
    "the\n"
    "folder COOKED (CONTENT/.cooked unless given). Only what has changed is made again.\n"
    "\n"
    "  --package FILE  put the index, all the cooked files and the .json, .wav and .ogg files of CONTENT in\n"
    "                  the package FILE too, when they have changed\n"
    "  --force         make everything again\n"
    "  --threads N     the threads to use, from 1 to 256 (default: one for each hardware thread)\n"
    "  --version       print the version and exit\n"
    "  --help          print this text and exit\n"
    "\n"
    "import-level makes a level of what the glTF file SCENE places, with the lights of the file beside it.\n"
    "SCENE and LEVEL are paths inside CONTENT: scenes/room.glb, and levels/room.level.json unless given. A\n"
    "level that is there already stays as it is, unless --force is given.\n"
    "\n"
    "It exits with 0 when everything is cooked, 1 when something is not, 2 when it is not used like this.\n";

struct Options
{
    kay::cook::CookOptions cook;
    u32 threads = 0;
    bool showVersion = false;
    bool showHelp = false;
};

// Prints what is wrong with the command line.
std::nullopt_t misused(std::string_view what, std::string_view argument)
{
    std::fprintf(stderr, "kay-cook: %.*s '%.*s'\n\n%.*s", static_cast<int>(what.size()), what.data(),
                 static_cast<int>(argument.size()), argument.data(), static_cast<int>(kUsage.size()),
                 kUsage.data());
    return std::nullopt;
}

[[nodiscard]] std::optional<Options> parseOptions(int argc, char** argv)
{
    Options options;
    std::vector<std::string_view> folders;
    for (int i = 1; i < argc; ++i)
    {
        const std::string_view argument = argv[i];
        if (argument == "--force")
        {
            options.cook.force = true;
        }
        else if (argument == "--package")
        {
            options.cook.package = i + 1 < argc ? argv[++i] : "";
            if (options.cook.package.empty())
            {
                return misused("--package wants a file, not", "");
            }
        }
        else if (argument == "--version")
        {
            options.showVersion = true;
        }
        else if (argument == "--help")
        {
            options.showHelp = true;
        }
        else if (argument == "--threads")
        {
            const std::string_view value = i + 1 < argc ? argv[++i] : "";
            const auto [end, error] =
                std::from_chars(value.data(), value.data() + value.size(), options.threads);
            if (error != std::errc{} || end != value.data() + value.size() || options.threads < 1 ||
                options.threads > 256)
            {
                return misused("--threads wants a number from 1 to 256, not", value);
            }
        }
        else if (argument.starts_with("-"))
        {
            return misused("unknown option", argument);
        }
        else
        {
            folders.push_back(argument);
        }
    }
    if (options.showVersion || options.showHelp)
    {
        return options;
    }
    if (folders.empty() || folders.size() > 2)
    {
        return misused("it wants one or two folders, not", folders.empty() ? "none" : folders.back());
    }
    options.cook.contentFolder = folders[0];
    options.cook.cookedFolder = folders.size() > 1 ? std::filesystem::path(folders[1])
                                                   : options.cook.contentFolder / kay::assets::kCookedFolder;
    return options;
}

// What follows import-level.
[[nodiscard]] std::optional<kay::cook::LevelImportOptions> parseLevelImport(int argc, char** argv)
{
    kay::cook::LevelImportOptions options;
    std::vector<std::string_view> paths;
    for (int i = 2; i < argc; ++i)
    {
        const std::string_view argument = argv[i];
        if (argument == "--force")
        {
            options.replace = true;
        }
        else if (argument.starts_with("-"))
        {
            return misused("import-level has no option", argument);
        }
        else
        {
            paths.push_back(argument);
        }
    }
    if (paths.size() < 2 || paths.size() > 3)
    {
        return misused("import-level wants a folder and a scene, not",
                       paths.empty() ? "nothing" : paths.back());
    }
    options.contentFolder = paths[0];
    options.scene = paths[1];
    options.level = paths.size() > 2 ? paths[2] : "";
    return options;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc > 1 && std::string_view(argv[1]) == "import-level")
    {
        const std::optional<kay::cook::LevelImportOptions> level = parseLevelImport(argc, argv);
        return !level ? 2 : kay::cook::importLevel(*level) ? 0 : 1;
    }
    const std::optional<Options> options = parseOptions(argc, argv);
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
        std::puts(std::format("kay-cook {} ({})", kay::versionString(), kay::buildCommit()).c_str());
        return 0;
    }
    const kay::Stopwatch stopwatch;
    kay::JobSystemDesc jobsDesc;
    jobsDesc.threadCount = options->threads;
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create(jobsDesc);
    if (!jobs)
    {
        return 1; // JobSystem::create has logged why
    }
    const kay::physics::PhysicsLibrary physics; // for the shapes of the collisions
    const std::optional<kay::cook::CookReport> report = kay::cook::cookContent(options->cook, *jobs);
    if (!report)
    {
        return 1; // cookContent has logged why
    }
    kay::logInfo("{} cooked, {} up to date, {} left out, {} failed in {:.2f} s; {} files written, {} reused, "
                 "{} removed; {:.1f} MiB in all",
                 report->cooked, report->upToDate, report->skipped, report->failed,
                 stopwatch.elapsedSeconds(), report->filesWritten, report->filesReused, report->filesRemoved,
                 static_cast<f64>(report->totalBytes) / (1024.0 * 1024.0));
    return report->failed == 0 ? 0 : 1;
}
