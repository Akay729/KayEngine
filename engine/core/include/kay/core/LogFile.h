// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <memory>
#include <optional>

namespace kay
{
/// Copies the log into a text file while it lives: one line per message, as the stderr output shows them but
/// without colors (formatLogLine). The first line says when the file was opened, in UTC. Every line is
/// flushed at once, so the file is complete up to the last message even when the process crashes.
///
/// Opening a file keeps the previous one: what is at the path is first renamed to the path followed by
/// ".old", replacing the previous ".old". Two processes that open the same path write two files, but the
/// first one's ends up named ".old".
class LogFile
{
public:
    /// Opens `path` and starts copying the log there. The folder must exist. On failure logs an Error and
    /// returns nullopt. A free sink slot is needed: at most 8 sinks at a time (addLogSink).
    [[nodiscard]] static std::optional<LogFile> open(const std::filesystem::path& path);
    /// Stops copying the log and closes the file.
    ~LogFile();
    LogFile(LogFile&& other) noexcept;
    LogFile& operator=(LogFile&& other) noexcept;
    LogFile(const LogFile&) = delete;
    LogFile& operator=(const LogFile&) = delete;

    /// The file the log is written to.
    [[nodiscard]] const std::filesystem::path& path() const;

    /// The name of the file kept from the previous opening: `path` followed by ".old".
    [[nodiscard]] static std::filesystem::path previousPath(const std::filesystem::path& path);

private:
    struct Impl;
    explicit LogFile(std::unique_ptr<Impl> impl);

    // On the heap, so that its address, which the log sink holds, does not change when the LogFile moves.
    std::unique_ptr<Impl> m_impl;
};
} // namespace kay
