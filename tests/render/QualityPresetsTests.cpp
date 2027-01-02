// SPDX-License-Identifier: MIT
// The quality presets, the list of the GPUs and the measure that chooses a preset
// (kay/render/QualityPresets.h). Without a GPU: the times of the measure are made up.
#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/CVar.h"
#include "kay/core/Types.h"
#include "kay/io/FileSystem.h"
#include "kay/io/Json.h"
#include "kay/io/Serialize.h"
#include "kay/io/SettingsFile.h"
#include "kay/render/QualityPresets.h"
#include "kay/render/RenderCVars.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/Renderer.h"
#include "kay/rhi/Device.h"

namespace
{

using kay::f32;
using kay::f64;
using kay::u32;
using kay::usize;
using kay::render::KnownGpu;
using kay::render::KnownGpus;
using kay::render::kQualities;
using kay::render::PresetApply;
using kay::render::PresetVariable;
using kay::render::Quality;
using kay::render::QualityChoice;
using kay::render::QualityMeter;
using kay::render::QualityPreset;
using kay::render::QualityPresets;

// The settings of a program, and their variables.
struct Program
{
    Program()
    {
        kay::render::Renderer::declarePasses(settings);
        kay::render::registerCVars(registry, settings);
    }

    kay::render::RenderSettings settings;
    kay::CVarRegistry registry;
};

[[nodiscard]] QualityPreset makePreset(Quality quality, std::string shadow, std::string anisotropy)
{
    QualityPreset preset;
    preset.quality = quality;
    preset.variables = {PresetVariable{"r.shadow.resolution", std::move(shadow)},
                        PresetVariable{"r.anisotropy", std::move(anisotropy)}};
    return preset;
}

[[nodiscard]] QualityPresets makePresets()
{
    QualityPresets presets;
    presets.presets = {makePreset(Quality::Low, "512", "2"), makePreset(Quality::Medium, "1024", "4"),
                       makePreset(Quality::High, "2048", "8"), makePreset(Quality::Ultra, "2048", "16")};
    return presets;
}

[[nodiscard]] kay::rhi::GpuInfo makeGpu(std::string name, u32 vendorId, u32 deviceId)
{
    kay::rhi::GpuInfo gpu;
    gpu.name = std::move(name);
    gpu.driver = "driver 1";
    gpu.vendorId = vendorId;
    gpu.deviceId = deviceId;
    return gpu;
}

[[nodiscard]] KnownGpu makeKnown(std::string name, u32 vendorId, u32 deviceId, Quality quality)
{
    KnownGpu known;
    known.name = std::move(name);
    known.vendorId = vendorId;
    known.deviceId = deviceId;
    known.quality = quality;
    return known;
}

// Gives the meter frames of `milliseconds`, one for each quality, until it stops; the frames that do not
// count are much slower. Returns how many frames it asked for.
u32 measure(QualityMeter& meter, const std::vector<f64>& milliseconds)
{
    u32 frames = 0;
    while (const std::optional<Quality> quality = meter.trying())
    {
        const bool warmUp =
            frames % (QualityMeter::kWarmUpFrames + QualityMeter::kFrames) < QualityMeter::kWarmUpFrames;
        meter.addFrame(warmUp ? 60.0 : milliseconds.at(static_cast<usize>(*quality)));
        ++frames;
    }
    return frames;
}

// A document of content/settings/, of the repository.
template <typename T>
[[nodiscard]] std::optional<T> readSettings(std::string_view name)
{
    kay::io::FileSystem files;
    if (!files.mount("content", KAY_TEST_CONTENT_DIR))
    {
        return std::nullopt;
    }
    const std::string path = "content:/settings/" + std::string(name);
    const std::optional<std::string> text = files.readText(path);
    const std::optional<kay::io::Json> json = text ? kay::io::Json::parse(*text, path) : std::nullopt;
    return json ? kay::io::fromJson<T>(*json, path) : std::nullopt;
}

} // namespace

TEST_CASE("render::QualityPresets: a preset becomes the default of its variables")
{
    Program program;
    const QualityPresets presets = makePresets();
    CHECK(kay::render::problemsIn(presets, program.registry).empty());
    // Looking for problems changes nothing.
    CHECK(program.settings.shadow.resolution == 2048);
    CHECK(program.settings.anisotropy == 8);

    // What the player has changed stays as it is; the rest follows the preset.
    program.settings.anisotropy = 16;
    kay::render::applyPreset(program.registry, *presets.find(Quality::Low), PresetApply::KeepChanges);
    CHECK(program.settings.shadow.resolution == 512);
    CHECK(program.settings.anisotropy == 16);
    CHECK(program.registry.execute("reset r.anisotropy").succeeded);
    CHECK(program.settings.anisotropy == 2);

    // The player chooses a preset: everything in it takes its value.
    program.settings.anisotropy = 16;
    kay::render::applyPreset(program.registry, *presets.find(Quality::Medium), PresetApply::Everything);
    CHECK(program.settings.shadow.resolution == 1024);
    CHECK(program.settings.anisotropy == 4);
}

TEST_CASE("render::QualityPresets: the settings file remembers only what the player changes")
{
    const kay::tests::ScratchDirectory folder("presets");
    kay::io::FileSystem files;
    REQUIRE(files.mount("user", folder.path(), kay::io::MountAccess::ReadWrite));
    const QualityPresets presets = makePresets();
    {
        Program program;
        kay::render::applyPreset(program.registry, *presets.find(Quality::Low), PresetApply::KeepChanges);
        kay::io::SettingsFile file(files, program.registry, {"user:/settings.json", 1, {}});
        file.load();
        // 8 is the default of the engine, but not that of the preset: it is a choice, and must stay.
        program.settings.anisotropy = 8;
        CHECK(file.save());
    }
    const std::optional<std::string> text = files.readText("user:/settings.json");
    REQUIRE(text);
    CHECK(text->find("r.anisotropy") != std::string::npos);
    CHECK(text->find("r.shadow.resolution") == std::string::npos);

    Program next;
    kay::render::applyPreset(next.registry, *presets.find(Quality::Low), PresetApply::KeepChanges);
    kay::io::SettingsFile file(files, next.registry, {"user:/settings.json", 1, {}});
    file.load();
    CHECK(next.settings.anisotropy == 8);
    CHECK(next.settings.shadow.resolution == 512);

    // Another preset, chosen by the player, takes the place of that choice too.
    kay::render::applyPreset(next.registry, *presets.find(Quality::Ultra), PresetApply::Everything);
    CHECK(file.save());
    const std::optional<std::string> after = files.readText("user:/settings.json");
    REQUIRE(after);
    CHECK(after->find("r.anisotropy") == std::string::npos);
}

TEST_CASE("render::QualityPresets: the mistakes of the presets are found")
{
    Program program;
    QualityPresets presets = makePresets();
    const auto problem = [&]
    {
        const std::vector<std::string> problems = kay::render::problemsIn(presets, program.registry);
        return problems.size() == 1 ? problems.front() : std::to_string(problems.size()) + " problems";
    };

    SUBCASE("a quality without a preset")
    {
        presets.presets.pop_back();
        CHECK(problem() == "0 presets for the quality Ultra");
    }
    SUBCASE("a preset that lacks a variable")
    {
        presets.presets.back().variables.pop_back();
        CHECK(problem() == "Ultra does not have the same variables as Low");
    }
    SUBCASE("a value that the variable does not take")
    {
        presets.presets.front().variables.front().value = "many";
        CHECK(problem().starts_with("Low: "));
    }
    SUBCASE("a value out of the range")
    {
        for (QualityPreset& preset : presets.presets)
        {
            preset.variables.push_back({"r.resolutionScale", "1"});
        }
        presets.presets.front().variables.back().value = "9";
        CHECK(problem() == "Low: r.resolutionScale is 9, which becomes 2");
    }
    SUBCASE("a variable that is not for the players")
    {
        for (QualityPreset& preset : presets.presets)
        {
            preset.variables.push_back({"r.shadow.depthBias", "2000"});
        }
        CHECK(problem() == "4 problems");
    }
    CHECK(program.settings.shadow.resolution == 2048);
}

TEST_CASE("render::QualityPresets: a preset with an unknown variable gives the others")
{
    Program program;
    QualityPreset preset = makePreset(Quality::Low, "512", "2");
    preset.variables.insert(preset.variables.begin(), PresetVariable{"r.nothing", "1"});
    const kay::tests::ExpectedErrors expected;
    kay::render::applyPreset(program.registry, preset, PresetApply::Everything);
    CHECK(program.settings.shadow.resolution == 512);
    CHECK(program.settings.anisotropy == 2);
}

TEST_CASE("render::KnownGpus: a GPU is found by its identifiers, otherwise by its name")
{
    KnownGpus known;
    known.gpus = {makeKnown("Radeon 610M", 0, 0, Quality::Low),
                  makeKnown("NVIDIA GeForce RTX 4060", 0x10de, 0x2882, Quality::Ultra),
                  makeKnown("llvmpipe", 0, 0, Quality::Low)};
    const auto qualityOf = [&known](const kay::rhi::GpuInfo& gpu)
    {
        const KnownGpu* const found = known.find(gpu);
        return found != nullptr ? std::string(toString(found->quality)) : std::string("unknown");
    };
    CHECK(qualityOf(makeGpu("AMD Radeon 610M (RADV MENDOCINO)", 0x1002, 0x1506)) == "Low");
    CHECK(qualityOf(makeGpu("The same GPU under another name", 0x10de, 0x2882)) == "Ultra");
    // Another model with the same words in its name: its identifiers are others.
    CHECK(qualityOf(makeGpu("NVIDIA GeForce RTX 4060 Ti", 0x10de, 0x2803)) == "unknown");
    CHECK(qualityOf(makeGpu("LLVMpipe (LLVM 21.1.8, 256 bits)", 0x10005, 0)) == "Low");
    CHECK(qualityOf(makeGpu("Intel(R) Arc(TM) Graphics", 0x8086, 0x7d55)) == "unknown");

    // A new measure takes the place of the old one, and of what was known by name alone.
    known.add(makeKnown("NVIDIA GeForce RTX 4060", 0x10de, 0x2882, Quality::High));
    known.add(makeKnown("AMD Radeon 610M (RADV MENDOCINO)", 0x1002, 0x1506, Quality::Medium));
    known.add(makeKnown("Intel(R) Arc(TM) Graphics", 0x8086, 0x7d55, Quality::Medium));
    CHECK(known.gpus.size() == 4);
    CHECK(qualityOf(makeGpu("The same GPU under another name", 0x10de, 0x2882)) == "High");
    CHECK(qualityOf(makeGpu("AMD Radeon 610M", 0x1002, 0x1506)) == "Medium");
    CHECK(qualityOf(makeGpu("Intel(R) Arc(TM) Graphics", 0x8086, 0x7d55)) == "Medium");
}

TEST_CASE("render::QualityMeter: the highest preset within the budget")
{
    constexpr u32 kFramesOfPreset = QualityMeter::kWarmUpFrames + QualityMeter::kFrames;
    QualityMeter meter(14.0f);

    SUBCASE("a fast GPU tries them all")
    {
        CHECK(measure(meter, {1.0, 2.0, 3.0, 5.0}) == 4 * kFramesOfPreset);
        CHECK((meter.best() == Quality::Ultra));
        CHECK(std::ranges::equal(meter.milliseconds(), std::vector<f32>{1.0f, 2.0f, 3.0f, 5.0f}));
    }
    SUBCASE("it stops at the first beyond the budget")
    {
        CHECK(measure(meter, {6.0, 13.0, 21.0, 40.0}) == 3 * kFramesOfPreset);
        CHECK((meter.best() == Quality::Medium));
    }
    SUBCASE("a GPU too slow for all of them has Low")
    {
        CHECK(measure(meter, {45.0, 100.0, 200.0, 400.0}) == kFramesOfPreset);
        CHECK((meter.best() == Quality::Low));
    }
    SUBCASE("a GPU that takes ages for a frame is not kept busy for long")
    {
        u32 frames = 0;
        for (; meter.trying(); ++frames)
        {
            meter.addFrame(300.0);
        }
        CHECK(frames == 2 * 5); // a second and a half each: the warm-up, then the measure
        CHECK((meter.best() == Quality::Low));
        CHECK(std::ranges::equal(meter.milliseconds(), std::vector<f32>{300.0f}));

        // Never from a single frame: the first may have waited for something else.
        QualityMeter slowest(14.0f);
        for (frames = 0; slowest.trying(); ++frames)
        {
            slowest.addFrame(5000.0);
        }
        CHECK(frames == 2 * QualityMeter::kMinFrames);
    }
    SUBCASE("for the list of the GPUs it tries them all")
    {
        QualityMeter every(14.0f, true);
        // A faster Ultra does not make up for a High beyond the budget.
        CHECK(measure(every, {6.0, 13.0, 21.0, 12.0}) == 4 * kFramesOfPreset);
        CHECK((every.best() == Quality::Medium));
        CHECK(every.milliseconds().size() == kQualities.size());
    }
    SUBCASE("a few slow frames do not count")
    {
        for (u32 i = 0; i < kFramesOfPreset; ++i)
        {
            meter.addFrame(i % 5 == 0 ? 90.0 : 4.0);
        }
        REQUIRE(meter.milliseconds().size() == 1);
        CHECK(meter.milliseconds()[0] == 4.0f);
        CHECK((meter.trying() == Quality::Medium));
    }
}

TEST_CASE("render::QualityChoice: another GPU or driver makes the program choose again")
{
    const kay::rhi::GpuInfo gpu = makeGpu("GPU", 1, 2);
    QualityChoice choice;
    choice.quality = Quality::High;
    choice.gpu = "GPU";
    choice.driver = "driver 1";
    CHECK(choice.isFor(gpu));
    choice.driver = "driver 2";
    CHECK_FALSE(choice.isFor(gpu));
    choice.automatic = false; // the player's choice holds everywhere
    CHECK(choice.isFor(gpu));

    // Through its file.
    const std::optional<QualityChoice> read =
        kay::io::fromJson<QualityChoice>(kay::io::toJson(choice), "the choice");
    REQUIRE(read);
    CHECK((read->quality == Quality::High));
    CHECK_FALSE(read->automatic);
    CHECK(read->driver == "driver 2");
}

TEST_CASE("render::QualityPresets: the presets of the sandbox")
{
    const std::optional<QualityPresets> presets = readSettings<QualityPresets>("presets.json");
    REQUIRE(presets);
    Program program;
    for (const std::string& problem : kay::render::problemsIn(*presets, program.registry))
    {
        FAIL_CHECK(problem);
    }

    // High is what the engine does on its own, so that a program without presets, or with --frames, draws
    // like the one of a player.
    const QualityPreset* const high = presets->find(Quality::High);
    REQUIRE(high != nullptr);
    for (const PresetVariable& wanted : high->variables)
    {
        const kay::CVar* const variable = program.registry.find(wanted.name);
        REQUIRE(variable != nullptr);
        CHECK_MESSAGE(variable->textOf(variable->value()) == wanted.value, wanted.name);
    }
}

TEST_CASE("render::KnownGpus: the list of the repository")
{
    const std::optional<KnownGpus> known = readSettings<KnownGpus>("gpus.json");
    REQUIRE(known);
    const auto qualityOf = [&known](const kay::rhi::GpuInfo& gpu)
    {
        const KnownGpu* const found = known->find(gpu);
        return found != nullptr ? std::string(toString(found->quality)) : std::string("unknown");
    };
    CHECK(qualityOf(makeGpu("AMD Radeon 610M (RADV RAPHAEL_MENDOCINO)", 0x1002, 0x1506)) == "Low");
    CHECK(qualityOf(makeGpu("llvmpipe (LLVM 22.1.8, 256 bits)", 0x10005, 0)) == "Low");
    CHECK(qualityOf(makeGpu("AMD Radeon Graphics (RADV RENOIR)", 0x1002, 0x164c)) == "Medium");

    // A measure says the preset that the rule of QualityMeter chooses from its times.
    for (const KnownGpu& gpu : known->gpus)
    {
        if (gpu.milliseconds.empty())
        {
            continue;
        }
        CAPTURE(gpu.name);
        REQUIRE(gpu.milliseconds.size() == kQualities.size());
        QualityMeter meter;
        measure(meter, std::vector<f64>(gpu.milliseconds.begin(), gpu.milliseconds.end()));
        CHECK((meter.best() == gpu.quality));
    }
}
