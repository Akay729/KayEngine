// SPDX-License-Identifier: MIT
// The choice of the quality preset for a GPU (game::QualityControl): from the list, by measuring, or by the
// player, and from a run to the next. Without a GPU: what it says and how long it takes are made up.
#include <optional>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/CVar.h"
#include "kay/core/Types.h"
#include "kay/game/QualityControl.h"
#include "kay/io/FileSystem.h"
#include "kay/render/QualityPresets.h"
#include "kay/rhi/Device.h"

namespace
{

using kay::f64;
using kay::u32;
using kay::u64;
using kay::game::QualityControl;
using kay::render::Quality;
using kay::render::QualityMeter;

constexpr std::string_view kPresets = R"({
    "$type": "render.QualityPresets", "$version": 1, "presets": [
        { "quality": "low", "variables": [ { "name": "r.detail", "value": "1" } ] },
        { "quality": "medium", "variables": [ { "name": "r.detail", "value": "2" } ] },
        { "quality": "high", "variables": [ { "name": "r.detail", "value": "3" } ] },
        { "quality": "ultra", "variables": [ { "name": "r.detail", "value": "4" } ] } ] })";
constexpr std::string_view kGpus = R"({
    "$type": "render.KnownGpus", "$version": 1, "gpus": [
        { "name": "Known GPU", "vendorId": 1, "deviceId": 2, "quality": "high" } ] })";

[[nodiscard]] kay::rhi::GpuInfo makeGpu(std::string name, u32 vendorId, u32 deviceId)
{
    kay::rhi::GpuInfo gpu;
    gpu.name = std::move(name);
    gpu.driver = "driver 1";
    gpu.vendorId = vendorId;
    gpu.deviceId = deviceId;
    return gpu;
}

// A program with one variable, its content and the folder of its user, which outlives a run.
struct Run
{
    explicit Run(const kay::tests::ScratchDirectory& folder, std::string_view presets = kPresets)
        : control((mount(folder, presets), files), variables)
    {
        variables.addInt({"r.detail", "How much there is to see", kay::CVarFlags::Saved}, detail, 0, 10);
    }

    void mount(const kay::tests::ScratchDirectory& folder, std::string_view presets)
    {
        REQUIRE(files.mount("user", folder.path(), kay::io::MountAccess::ReadWrite));
        REQUIRE(files.mount("content", folder.path(), kay::io::MountAccess::ReadWrite));
        REQUIRE(files.writeTextAtomic("content:/settings/presets.json", presets));
        REQUIRE(files.writeTextAtomic("content:/settings/gpus.json", kGpus));
    }

    // Frames of `milliseconds` times the detail, until the measure ends.
    u32 measure(f64 milliseconds)
    {
        u32 frames = 0;
        kay::rhi::FrameTimings timings;
        timings.gpuTimesAvailable = true;
        bool going = true;
        while (going)
        {
            REQUIRE(frames < 1000);
            ++frames;
            timings.frameNumber = frames;
            timings.gpuMilliseconds = milliseconds * static_cast<f64>(detail);
            going = control.addFrame(timings);
            if (going)
            {
                CHECK(control.addFrame(timings)); // the same frame again does not count
            }
        }
        return frames;
    }

    kay::io::FileSystem files;
    kay::CVarRegistry variables;
    u32 detail = 7;
    QualityControl control;
};

} // namespace

TEST_CASE("game::QualityControl: a GPU of the list has its preset, and keeps it")
{
    const kay::tests::ScratchDirectory folder("quality");
    const kay::rhi::GpuInfo gpu = makeGpu("Known GPU", 1, 2);
    {
        Run run(folder);
        REQUIRE(run.control.load());
        CHECK_FALSE(run.control.quality().has_value());
        run.control.apply(); // nothing is known yet
        CHECK(run.detail == 7);
        CHECK(run.control.chooseFor(gpu));
        CHECK((run.control.quality() == Quality::High));
        CHECK(run.control.automatic());
        run.control.apply();
        CHECK(run.detail == 3);
        CHECK_FALSE(run.control.customized());
        run.detail = 5;
        CHECK(run.control.customized());
    }
    Run next(folder);
    REQUIRE(next.control.load());
    next.control.apply(); // before there is a device
    CHECK(next.detail == 3);
    CHECK(next.control.chooseFor(gpu));

    // The same file on another computer: the GPU is not in the list.
    CHECK_FALSE(next.control.chooseFor(makeGpu("Other GPU", 1, 3)));
    CHECK_FALSE(next.control.quality().has_value());
}

TEST_CASE("game::QualityControl: an unknown GPU is measured once")
{
    const kay::tests::ScratchDirectory folder("quality");
    const kay::rhi::GpuInfo gpu = makeGpu("Other GPU", 1, 3);
    {
        Run run(folder);
        REQUIRE(run.control.load());
        REQUIRE_FALSE(run.control.chooseFor(gpu));
        run.control.startMeasure(gpu);
        CHECK(run.control.measuring());
        CHECK(run.detail == 1); // it begins with Low
        // 6, 12 and 18 ms: the third is beyond the budget of 60 frames per second.
        CHECK(run.measure(6.0) == 3 * (QualityMeter::kWarmUpFrames + QualityMeter::kFrames));
        CHECK_FALSE(run.control.measuring());
        CHECK((run.control.quality() == Quality::Medium));
        CHECK(run.control.automatic());
        CHECK(run.detail == 2);
        CHECK(run.control.milliseconds().size() == 3);
    }
    Run next(folder);
    REQUIRE(next.control.load());
    CHECK(next.control.chooseFor(gpu));
    CHECK((next.control.quality() == Quality::Medium));

    // A new driver may be faster: it is measured again.
    kay::rhi::GpuInfo updated = gpu;
    updated.driver = "driver 2";
    CHECK_FALSE(next.control.chooseFor(updated));
}

TEST_CASE("game::QualityControl: the choice of the player holds on every GPU until it is forgotten")
{
    const kay::tests::ScratchDirectory folder("quality");
    const kay::rhi::GpuInfo gpu = makeGpu("Known GPU", 1, 2);
    {
        Run run(folder);
        REQUIRE(run.control.load());
        run.control.startMeasure(gpu);
        run.control.choose(Quality::Ultra); // the player does not wait for the end of the measure
        CHECK_FALSE(run.control.measuring());
        CHECK(run.detail == 4);
    }
    {
        Run run(folder);
        REQUIRE(run.control.load());
        CHECK(run.control.chooseFor(makeGpu("Other GPU", 1, 3)));
        CHECK((run.control.quality() == Quality::Ultra));
        CHECK_FALSE(run.control.automatic());
        // For this run only, as from the command line.
        run.control.use(Quality::Low);
        CHECK(run.detail == 1);
    }
    Run next(folder);
    REQUIRE(next.control.load());
    CHECK((next.control.quality() == Quality::Ultra));
    next.control.forget();
    CHECK(next.control.chooseFor(gpu));
    CHECK((next.control.quality() == Quality::High));
}

TEST_CASE("game::QualityControl: without good presets the defaults of the engine stay")
{
    const kay::tests::ScratchDirectory folder("quality");
    Run run(folder, R"({ "$type": "render.QualityPresets", "$version": 1, "presets": [] })");
    const kay::rhi::GpuInfo gpu = makeGpu("Other GPU", 1, 3);
    {
        const kay::tests::ExpectedErrors expected;
        CHECK_FALSE(run.control.load());
    }
    CHECK_FALSE(run.control.hasPresets());
    CHECK(run.control.chooseFor(gpu)); // nothing to measure
    run.control.startMeasure(gpu);
    CHECK_FALSE(run.control.measuring());
    run.control.use(Quality::Low);
    run.control.apply();
    CHECK(run.detail == 7);
}
