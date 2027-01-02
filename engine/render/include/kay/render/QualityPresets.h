// SPDX-License-Identifier: MIT
// The quality of the image in one choice, Low, Medium, High or Ultra, and how the program makes it for the
// player the first time that it runs on a GPU.
#pragma once

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Reflection.h"
#include "kay/core/Types.h"

namespace kay
{
class CVarRegistry;
}

namespace kay::rhi
{
struct GpuInfo;
}

namespace kay::render
{

enum class Quality : u8
{
    Low,    // for the weakest integrated GPUs, and for who draws without a GPU
    Medium, // for the other integrated GPUs
    High,   // for a discrete GPU: every technique at the quality it was made for
    Ultra,  // for who has time to spare
};

inline constexpr std::array kQualities = {Quality::Low, Quality::Medium, Quality::High, Quality::Ultra};

// "Low", "Medium", "High", "Ultra".
[[nodiscard]] std::string_view toString(Quality quality);

// A variable of the registry and the value that a preset gives it, as one types it in the console.
struct PresetVariable
{
    std::string name; // "r.shadow.resolution"
    std::string value;

    [[nodiscard]] bool operator==(const PresetVariable&) const = default;
};

struct QualityPreset
{
    Quality quality = Quality::Low;
    std::vector<PresetVariable> variables;
};

// The presets of a game: data, in content:/settings/presets.json.
struct QualityPresets
{
    std::vector<QualityPreset> presets;

    // nullptr when there is none for it.
    [[nodiscard]] const QualityPreset* find(Quality quality) const;
};

// What is wrong in the presets, a line for each thing; empty when they are good. Each quality has one preset,
// the presets have the same variables, so that nothing of one remains when another takes its place, and the
// registry has those variables and takes the values.
[[nodiscard]] std::vector<std::string> problemsIn(const QualityPresets& presets, CVarRegistry& variables);

enum class PresetApply : u8
{
    KeepChanges, // what the player has changed stays: at the start of the program
    Everything,  // every variable of the preset takes its value: when the player chooses it
};

// Makes the values of the preset the defaults of its variables (CVarRegistry::setDefault): the settings file
// then goes on remembering only what the player has changed. A variable that the registry does not have, or a
// value that it does not take, is a warning in the log.
void applyPreset(CVarRegistry& variables, const QualityPreset& preset, PresetApply apply);

// A GPU that somebody has tried, and the preset that suits it.
struct KnownGpu
{
    std::string name; // GpuInfo::name
    // GpuInfo::vendorId and deviceId; 0 when unknown: then the name decides, and a part of it is enough.
    u32 vendorId = 0;
    u32 deviceId = 0;
    Quality quality = Quality::Low;
    // What the preset was chosen from: the driver, the scene and the size of the image, and the milliseconds
    // that the GPU takes for a frame with each preset, from Low on, as far as they were measured. All empty
    // for a GPU that nobody has measured yet.
    std::string driver;
    std::string scene;
    u32 width = 0;
    u32 height = 0;
    std::vector<f32> milliseconds;
};

// The list of the GPUs, in content:/settings/gpus.json: it grows with every machine that is tried.
struct KnownGpus
{
    std::vector<KnownGpu> gpus;

    // The one with the identifiers of `gpu`, otherwise the one whose name is in its name; nullptr for a GPU
    // that is not in the list.
    [[nodiscard]] const KnownGpu* find(const rhi::GpuInfo& gpu) const;
    // Puts `gpu` in the list, in the place of what there was for the same identifiers, or name without them.
    void add(KnownGpu gpu);
};

// The quality in use on this machine, in user:/quality.json.
struct QualityChoice
{
    Quality quality = Quality::Low;
    bool automatic = true; // chosen by the program, not by the player
    // The GPU and the driver that the program chose it for: with others it chooses again.
    std::string gpu;
    std::string driver;

    // False when the program must choose again: it had chosen for another GPU, or another driver.
    [[nodiscard]] bool isFor(const rhi::GpuInfo& info) const;
};

// Chooses the preset for a GPU that is not in the list by trying them, from Low up, as long as they are fast
// enough. It does not draw: every frame the program draws with the quality of `trying`, and tells how long
// the GPU took.
//
//     QualityMeter meter;
//     while (const std::optional<Quality> quality = meter.trying())
//     {
//         applyPreset(variables, *presets.find(*quality), PresetApply::Everything);
//         ...; // draw a frame
//         meter.addFrame(gpuMilliseconds);
//     }
//     use(meter.best());
class QualityMeter
{
public:
    // The frames of each preset that do not count: the GPU is still finishing those of the preset before, and
    // raises its clock.
    static constexpr u32 kWarmUpFrames = 20;
    // Those that do: their median.
    static constexpr u32 kFrames = 30;
    // On a very slow GPU both end before, after this many milliseconds and no less than these frames: nobody
    // waits a minute to learn that the quality is Low.
    static constexpr f64 kMaxMilliseconds = 1500.0;
    static constexpr u32 kMinFrames = 3;
    // A preset must leave some time free: the scene of the measure is not the heaviest of the game.
    static constexpr f32 kBudgetMilliseconds = 1000.0f / 60.0f * 0.85f;

    // `everyPreset` goes on to Ultra even beyond the budget, for the list of the GPUs.
    explicit QualityMeter(f32 budgetMilliseconds = kBudgetMilliseconds, bool everyPreset = false);

    // The quality to draw the next frame with; nullopt when the measure is over.
    [[nodiscard]] std::optional<Quality> trying() const;
    // How long the GPU took for a frame.
    void addFrame(f64 milliseconds);
    // The highest quality within the budget; Low when none is. What is known so far, before the end.
    [[nodiscard]] Quality best() const { return m_best; }
    // The milliseconds of each preset tried, from Low on.
    [[nodiscard]] std::span<const f32> milliseconds() const { return m_milliseconds; }

private:
    f32 m_budget = 0.0f;
    bool m_everyPreset = false;
    Quality m_best = Quality::Low;
    bool m_stillWithin = true;
    std::vector<f32> m_milliseconds;
    std::vector<f32> m_frames; // of the preset on trial
    bool m_warm = false;
    u32 m_frameCount = 0; // of the warm-up, then of the measure
    f64 m_spent = 0.0;    // the milliseconds of those frames
};

KAY_DESCRIBED(Quality);
KAY_DESCRIBED(PresetVariable);
KAY_DESCRIBED(QualityPreset);
KAY_DESCRIBED(QualityPresets);
KAY_DESCRIBED(KnownGpu);
KAY_DESCRIBED(KnownGpus);
KAY_DESCRIBED(QualityChoice);

} // namespace kay::render
