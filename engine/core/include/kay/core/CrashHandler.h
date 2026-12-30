// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <memory>
#include <optional>

namespace kay
{
/// While it lives, a crash of the process is reported before the process ends: the signal, the address, the
/// thread and its calls (StackTrace), on stderr and at the end of the log file. It covers invalid memory
/// accesses, illegal instructions, arithmetic errors and std::abort(), whoever calls it; the errors of
/// fatalError() are already in the log, with their calls, and are not reported twice.
///
/// The process then ends as it would have without it: with the same signal, and the same core dump.
///
///     std::optional<kay::LogFile> logFile = kay::LogFile::open(path);
///     std::optional<kay::CrashHandler> crashHandler = kay::CrashHandler::install(path);
///
/// The report is written from a signal handler, where little is allowed: function names stay as the compiler
/// wrote them (c++filt makes them readable). A stack overflow is reported only on the thread that called
/// install(): the others have no spare stack to run the handler on. Linux only for now.
class CrashHandler
{
public:
    /// `logFile`: the file of a LogFile that is already open, or empty for stderr only. One at a time in a
    /// process. On failure logs why and returns nullopt: the program can go on without it.
    [[nodiscard]] static std::optional<CrashHandler> install(const std::filesystem::path& logFile = {});
    /// Puts back what handled the signals before. On the thread that called install().
    ~CrashHandler();
    CrashHandler(CrashHandler&& other) noexcept;
    CrashHandler& operator=(CrashHandler&& other) noexcept;
    CrashHandler(const CrashHandler&) = delete;
    CrashHandler& operator=(const CrashHandler&) = delete;

    /// Defined in the source file, which also keeps the pointer that the signal handler reads.
    struct Impl;

private:
    explicit CrashHandler(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};
} // namespace kay
