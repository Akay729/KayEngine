// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <span>
#include <string>

#include "kay/core/Types.h"

struct SDL_Process;

namespace kay::platform
{

// A program the engine runs while its frame loop goes on, for example the shader build that F5 starts in the
// sandbox. The program's standard output and standard error are collected together, in the order they
// arrive; its standard input is empty. It goes through SDL's process API, so it works the same on Linux and
// Windows, and it needs no Platform. Main thread only, like the rest of platform.
//
//     std::optional<Process> build = Process::start(arguments);
//     // at every iteration of the frame loop:
//     if (build && build->poll())
//     {
//         // ended: build->exitCode(), build->output()
//     }
class Process
{
public:
    // Output kept at most: what comes after is dropped, and output() ends with a note that says so.
    static constexpr usize kMaxOutputBytes = 4 * 1024 * 1024;
    // How long the destructor waits for a running program to end once asked, before it forces it.
    static constexpr f64 kStopTimeoutSeconds = 2.0;

    // Starts the program `arguments[0]` with the other arguments, in the current working directory. Give the
    // program as an absolute path: whether a bare name is looked up in PATH depends on the system. nullopt
    // (logged) when it cannot start, for example when the program does not exist.
    [[nodiscard]] static std::optional<Process> start(std::span<const std::string> arguments);
    // A program still running is asked to end, forced to after kStopTimeoutSeconds, and waited for.
    ~Process();
    Process(Process&& other) noexcept;
    Process& operator=(Process&& other) noexcept;
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;

    // Collects the output written so far and checks whether the program has ended, without waiting. True once
    // it has ended: then output() holds everything it wrote and exitCode() is final. Call it often while the
    // program runs, for example once per frame: a program whose output nobody reads stops when the pipe
    // between the two is full.
    bool poll();
    // Waits for the program to end, collecting its output. Blocks the caller: for tests and tools.
    void wait();
    // As of the last poll or wait.
    [[nodiscard]] bool hasEnded() const { return m_ended; }
    // Once the program has ended, its exit code: 0 usually means success. On Linux a signal that ended it
    // gives minus its number. 0 while it runs.
    [[nodiscard]] int exitCode() const { return m_exitCode; }
    // What the program wrote, standard output and standard error together, up to the last poll or wait.
    [[nodiscard]] const std::string& output() const { return m_output; }

private:
    explicit Process(SDL_Process* process) : m_process(process) {}
    // Appends the output the program has written so far, without waiting for more.
    void readOutput();
    // Ends the program if it still runs and frees it.
    void release();

    SDL_Process* m_process = nullptr;
    std::string m_output;
    bool m_outputTruncated = false;
    bool m_ended = false;
    int m_exitCode = 0;
};

} // namespace kay::platform
