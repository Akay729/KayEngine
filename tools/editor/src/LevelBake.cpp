// SPDX-License-Identifier: MIT
#include "LevelBake.h"

#include <charconv>
#include <format>
#include <system_error>
#include <utility>
#include <vector>

#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"

namespace kay::editor
{
namespace
{

// What a line with the progress starts with: BakeCommand.h says how kay-bake writes it.
constexpr std::string_view kProgressLine = "progress ";
constexpr std::string_view kErrorLevel = "[error]"; // as the log writes it (Log.h)

[[nodiscard]] const char* programName(LevelBake::State state)
{
    return state == LevelBake::State::Baking ? "kay-bake" : "kay-cook";
}

// The lines of `output` that `isWanted` wants.
template <typename Wanted>
[[nodiscard]] std::string linesOf(std::string_view output, const Wanted& isWanted)
{
    std::string text;
    while (!output.empty())
    {
        const usize end = output.find('\n');
        const std::string_view line =
            output.substr(0, end == std::string_view::npos ? output.size() : end + 1);
        if (isWanted(line))
        {
            text += line;
        }
        output.remove_prefix(line.size());
    }
    return text;
}

// What a program has written for who reads it.
[[nodiscard]] std::string withoutProgress(std::string_view output)
{
    return linesOf(output, [](std::string_view line) { return !line.starts_with(kProgressLine); });
}

// The errors that a program has logged, or all that it has written when there are none.
[[nodiscard]] std::string errorsOf(const std::string& output)
{
    std::string errors = linesOf(output, [](std::string_view line)
                                 { return line.find(kErrorLevel) != std::string_view::npos; });
    return errors.empty() ? output : errors;
}

} // namespace

std::optional<BakeProgress> lastBakeProgress(std::string_view output)
{
    // The last line that is whole.
    const usize end = output.rfind('\n');
    if (end == std::string_view::npos)
    {
        return std::nullopt;
    }
    output = output.substr(0, end);
    usize at = output.rfind(kProgressLine);
    while (at != std::string_view::npos && at != 0 && output[at - 1] != '\n')
    {
        at = output.rfind(kProgressLine, at - 1);
    }
    if (at == std::string_view::npos)
    {
        return std::nullopt;
    }
    const std::string_view line = output.substr(at + kProgressLine.size());
    const char* const last = line.data() + line.size();
    BakeProgress progress;
    const auto done = std::from_chars(line.data(), last, progress.done);
    if (done.ec != std::errc{} || done.ptr == last || *done.ptr != ' ')
    {
        return std::nullopt;
    }
    const auto left = std::from_chars(done.ptr + 1, last, progress.secondsLeft);
    return left.ec == std::errc{} ? std::optional(progress) : std::nullopt;
}

void LevelBake::start(const BakeTools& tools, std::string level, u32 samples)
{
    KAY_ASSERT(!isRunning());
    m_tools = tools;
    m_level = std::move(level);
    m_samples = samples;
    m_errors.clear();
    m_stopwatch.reset();
    run(State::Preparing);
}

void LevelBake::cancel()
{
    if (isRunning())
    {
        end(State::Cancelled);
        logInfo("The lightmaps of {} are not computed: those that were there stay", m_level);
    }
}

bool LevelBake::update()
{
    if (!m_process)
    {
        return false;
    }
    const bool ended = m_process->poll();
    if (m_state == State::Baking)
    {
        if (const std::optional<BakeProgress> progress = lastBakeProgress(m_process->output()))
        {
            m_progress = progress;
        }
    }
    if (!ended)
    {
        return false;
    }
    if (const int exitCode = m_process->exitCode(); exitCode != 0)
    {
        const std::string output = withoutProgress(m_process->output());
        logError("{} failed (exit code {}):\n{}", programName(m_state), exitCode, output);
        m_errors = errorsOf(output);
        end(State::Failed);
        return false;
    }
    logDebug("{}:\n{}", programName(m_state), withoutProgress(m_process->output()));
    if (m_state == State::Finishing)
    {
        end(State::Done);
        logInfo("The lightmaps of {} are ready, in {:.0f} s", m_level, m_seconds);
        return true;
    }
    run(m_state == State::Preparing ? State::Baking : State::Finishing);
    return false;
}

void LevelBake::run(State state)
{
    m_state = state;
    m_progress.reset();
    const std::string content = toUtf8String(m_tools.contentFolder);
    std::vector<std::string> arguments;
    if (state == State::Baking)
    {
        arguments = {toUtf8String(m_tools.baker), content, m_level, "--progress", "--background", "--samples",
                     std::to_string(m_samples)};
    }
    else
    {
        arguments = {toUtf8String(m_tools.cooker), content};
    }
    m_process = platform::Process::start(arguments);
    if (!m_process)
    {
        m_errors = std::format("{} cannot be run: see the log", arguments.front());
        end(State::Failed);
    }
}

void LevelBake::end(State state)
{
    m_seconds = m_stopwatch.elapsedSeconds();
    m_process.reset(); // one that runs is ended, and waited for
    m_progress.reset();
    m_state = state;
}

} // namespace kay::editor
