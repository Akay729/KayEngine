// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <span>
#include <string>
#include <vector>

#include "kay/core/Types.h"
#include "kay/render/QualityPresets.h"
#include "kay/rhi/Device.h"

namespace kay
{
class CVarRegistry;
}

namespace kay::io
{
class FileSystem;
}

namespace kay::game
{

struct QualityControlDesc
{
    std::string presets = "content:/settings/presets.json"; // render::QualityPresets
    std::string gpus = "content:/settings/gpus.json";       // render::KnownGpus
    // Where the choice is remembered from a run to the next (render::QualityChoice), in a mount that can be
    // written. Empty: nowhere.
    std::string choice = "user:/quality.json";
};

// The quality preset in use: it finds the one for the GPU, the first time and when the GPU or its driver
// changes, and remembers the one that the player chooses.
//
// A preset gives its variables their defaults (render::applyPreset), so it comes before the settings file of
// the player, and again each time that the program chooses another:
//
//     QualityControl quality(files, variables);
//     const auto applySettings = [&] { quality.apply(); settingsFile.load(); applyCommandLine(); };
//     quality.load();
//     applySettings();
//     ...; // the device
//     if (!quality.chooseFor(device.gpuInfo()))
//     {
//         quality.startMeasure(device.gpuInfo());
//     }
//     applySettings();
//     while (running)
//     {
//         if (quality.measuring() && !quality.addFrame(device.frameTimings())) { applySettings(); }
//         ...; // while it measures: no vsync, no frame-rate limit, nothing written to the settings file
//     }
//
// For the thread that uses the variables. The file system and the registry must outlive it.
class QualityControl
{
public:
    QualityControl(const io::FileSystem& files, CVarRegistry& variables, QualityControlDesc desc = {});

    // Reads the presets, the list of the GPUs and the choice of the runs before. False (logged) when the
    // presets are missing or wrong: the variables then keep the defaults of the engine, and the functions
    // below do nothing. A list or a choice that cannot be read is a warning, as if it were empty.
    bool load();
    [[nodiscard]] bool hasPresets() const { return !m_presets.presets.empty(); }

    // The quality in use; nullopt until one is known.
    [[nodiscard]] std::optional<render::Quality> quality() const;
    // True when the program chose it, not the player.
    [[nodiscard]] bool automatic() const { return !m_choice || m_choice->automatic; }
    // True when the variables are not all those of the preset: the player has changed some.
    [[nodiscard]] bool customized() const;
    // Gives the variables of the preset in use their defaults, and their values (render::applyPreset).
    void apply();

    // The player's choice: every variable of the preset takes its value, and the choice is remembered. It
    // ends a measure.
    void choose(render::Quality quality);
    // The same for this run only, for the command line.
    void use(render::Quality quality);
    // The program's choice for `gpu`: the one of the runs before when it still holds, or the one of the list
    // of the GPUs. False when neither says anything: startMeasure finds it out. Then call apply.
    [[nodiscard]] bool chooseFor(const rhi::GpuInfo& gpu);
    // Forgets the choice, also the player's: then chooseFor again.
    void forget();

    // Chooses by drawing some frames with each preset (render::QualityMeter). `everyPreset` tries them all,
    // for the list of the GPUs.
    void startMeasure(const rhi::GpuInfo& gpu, bool everyPreset = false);
    [[nodiscard]] bool measuring() const { return m_meter.has_value(); }
    // The times of the latest frame that the GPU has finished, once per frame. It applies the preset to draw
    // the next frame with. False when the measure has just ended, and the quality is known.
    bool addFrame(const rhi::FrameTimings& timings);
    // Of the last measure, a figure for each preset tried, from Low on.
    [[nodiscard]] std::span<const f32> milliseconds() const { return m_milliseconds; }

private:
    void applyPresetOf(render::Quality quality) const;
    // Writes the choice. A failure is only logged: the program chooses again the next time.
    void remember() const;

    const io::FileSystem& m_files;
    CVarRegistry& m_variables;
    QualityControlDesc m_desc;
    render::QualityPresets m_presets;
    render::KnownGpus m_gpus;
    std::optional<render::QualityChoice> m_choice;

    std::optional<render::QualityMeter> m_meter;
    std::optional<render::Quality> m_trying; // the preset applied for it
    rhi::GpuInfo m_measuredGpu;
    u64 m_lastFrame = 0; // FrameTimings::frameNumber of the last frame given to it
    std::vector<f32> m_milliseconds;
};

} // namespace kay::game
