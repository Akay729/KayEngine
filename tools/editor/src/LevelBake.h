// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/platform/Process.h"

namespace kay::editor
{

// The programs that compute the lightmaps of a level, by their absolute paths, and the folder that they work
// in.
struct BakeTools
{
    std::filesystem::path cooker; // kay-cook
    std::filesystem::path baker;  // kay-bake
    std::filesystem::path contentFolder;
};

// How far kay-bake has come, as it writes with --progress.
struct BakeProgress
{
    f32 done = 0.0f;       // of the rays, from 0 to 1
    f64 secondsLeft = 0.0; // about: of the rays
};

// The last one in what kay-bake has written so far (bake::progressLine); nullopt when there is none yet.
[[nodiscard]] std::optional<BakeProgress> lastBakeProgress(std::string_view output);

// Computes the lightmaps of a level while the editor goes on: kay-cook prepares the meshes, kay-bake makes
// the light, and kay-cook puts it where the game reads it. They are programs of their own, those that one
// runs by hand: an editor that waited for them would be still for seconds at a time, and what goes wrong on
// the GPU for them does not take the editor, and what is not saved, with it.
class LevelBake
{
public:
    enum class State : u8
    {
        Idle,      // nothing has been asked yet
        Preparing, // kay-cook
        Baking,    // kay-bake
        Finishing, // kay-cook, with what kay-bake has written
        Done,
        Failed,
        Cancelled,
    };

    // `level` is the path of its file inside the content folder, "levels/room.level.json", and `samples` what
    // kay-bake takes for each texel. Not while another one runs. When a program cannot start the state is
    // Failed.
    void start(const BakeTools& tools, std::string level, u32 samples);
    // Ends the program that runs: the lightmaps that were there stay. Nothing when none runs.
    void cancel();
    // Once per frame. True when the cooked lightmaps may have changed: once for each that ends in Done.
    [[nodiscard]] bool update();

    [[nodiscard]] State state() const { return m_state; }
    [[nodiscard]] bool isRunning() const { return m_process.has_value(); }
    // While kay-bake computes the light.
    [[nodiscard]] const std::optional<BakeProgress>& progress() const { return m_progress; }
    // Since start; of the whole of it, once it has ended.
    [[nodiscard]] f64 seconds() const { return isRunning() ? m_stopwatch.elapsedSeconds() : m_seconds; }
    // The errors of the program that failed, or all that it has written when it does not say which they are.
    // Empty otherwise.
    [[nodiscard]] const std::string& errors() const { return m_errors; }

private:
    void run(State state);
    void end(State state);

    BakeTools m_tools;
    std::string m_level;
    u32 m_samples = 0;
    State m_state = State::Idle;
    std::optional<platform::Process> m_process;
    std::optional<BakeProgress> m_progress;
    Stopwatch m_stopwatch;
    f64 m_seconds = 0.0;
    std::string m_errors;
};

} // namespace kay::editor
