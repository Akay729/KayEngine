// SPDX-License-Identifier: MIT
#include "kay/platform/Process.h"

#include <array>
#include <chrono>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_properties.h>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"

namespace kay::platform
{
namespace
{

// Pause between two checks while waiting for a program to end.
constexpr std::chrono::milliseconds kWaitInterval{1};
constexpr usize kReadChunkBytes = 4096;
constexpr std::string_view kTruncatedNote = "\n[output truncated]\n";

// "cmake --build build/debug" for the log.
[[nodiscard]] std::string commandLine(std::span<const std::string> arguments)
{
    std::string line;
    for (const std::string& argument : arguments)
    {
        if (!line.empty())
        {
            line += ' ';
        }
        line += argument;
    }
    return line;
}

} // namespace

std::optional<Process> Process::start(std::span<const std::string> arguments)
{
    KAY_ASSERT_MSG(!arguments.empty(), "Process::start needs at least the program");
    // SDL wants the arguments as C strings, ending with a null pointer.
    std::vector<const char*> argv;
    argv.reserve(arguments.size() + 1);
    for (const std::string& argument : arguments)
    {
        argv.push_back(argument.c_str());
    }
    argv.push_back(nullptr);

    const SDL_PropertiesID properties = SDL_CreateProperties();
    if (properties == 0)
    {
        logError("Cannot start {}: SDL_CreateProperties failed: {}", arguments[0], SDL_GetError());
        return std::nullopt;
    }
    // Standard error goes into standard output: the two arrive in order, in one stream that never blocks.
    SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    SDL_Process* const process = SDL_CreateProcessWithProperties(properties);
    SDL_DestroyProperties(properties);
    if (process == nullptr)
    {
        logError("Cannot start {}: {}", commandLine(arguments), SDL_GetError());
        return std::nullopt;
    }
    logDebug("Started {}", commandLine(arguments));
    return Process(process);
}

Process::~Process()
{
    release();
}

Process::Process(Process&& other) noexcept
    : m_process(std::exchange(other.m_process, nullptr)), m_output(std::move(other.m_output)),
      m_outputTruncated(other.m_outputTruncated), m_ended(other.m_ended), m_exitCode(other.m_exitCode)
{
}

Process& Process::operator=(Process&& other) noexcept
{
    if (this != &other)
    {
        release();
        m_process = std::exchange(other.m_process, nullptr);
        m_output = std::move(other.m_output);
        m_outputTruncated = other.m_outputTruncated;
        m_ended = other.m_ended;
        m_exitCode = other.m_exitCode;
    }
    return *this;
}

bool Process::poll()
{
    KAY_ASSERT(m_process != nullptr);
    if (m_ended)
    {
        return true;
    }
    readOutput();
    int exitCode = 0;
    if (SDL_WaitProcess(m_process, false, &exitCode))
    {
        // Everything the program wrote is in the pipe by now: read what came after the first read.
        readOutput();
        m_exitCode = exitCode;
        m_ended = true;
    }
    return m_ended;
}

void Process::wait()
{
    // SDL_WaitProcess cannot block here: a program that fills the pipe would wait for a read that never
    // comes.
    while (!poll())
    {
        std::this_thread::sleep_for(kWaitInterval);
    }
}

void Process::readOutput()
{
    SDL_IOStream* const stream = SDL_GetProcessOutput(m_process);
    if (stream == nullptr)
    {
        return;
    }
    std::array<char, kReadChunkBytes> chunk{};
    // The stream does not block: 0 means no data for now, the end of the output, or an error.
    for (usize read = SDL_ReadIO(stream, chunk.data(), chunk.size()); read > 0;
         read = SDL_ReadIO(stream, chunk.data(), chunk.size()))
    {
        // Once the output is full the rest is still read, so the program never waits on the pipe.
        if (m_outputTruncated)
        {
            continue;
        }
        if (m_output.size() + read > kMaxOutputBytes)
        {
            m_output.append(chunk.data(), kMaxOutputBytes - m_output.size());
            m_output += kTruncatedNote;
            m_outputTruncated = true;
            continue;
        }
        m_output.append(chunk.data(), read);
    }
}

void Process::release()
{
    if (m_process == nullptr)
    {
        return;
    }
    if (!m_ended && !SDL_WaitProcess(m_process, false, nullptr))
    {
        logDebug("Stopping a program that is still running");
        SDL_KillProcess(m_process, false);
        const Stopwatch stopwatch;
        while (!SDL_WaitProcess(m_process, false, nullptr))
        {
            if (stopwatch.elapsedSeconds() > kStopTimeoutSeconds)
            {
                logWarn("A program did not stop within {} s: forcing it", kStopTimeoutSeconds);
                SDL_KillProcess(m_process, true);
                // Killed, it writes nothing more, so the blocking wait cannot hang on a full pipe.
                SDL_WaitProcess(m_process, true, nullptr);
                break;
            }
            readOutput(); // keeps the pipe from filling up while the program ends
            std::this_thread::sleep_for(kWaitInterval);
        }
    }
    SDL_DestroyProcess(m_process);
    m_process = nullptr;
}

} // namespace kay::platform
