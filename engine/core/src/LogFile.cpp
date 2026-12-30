// SPDX-License-Identifier: MIT
#include "kay/core/LogFile.h"

#include <cerrno>
#include <chrono>
#include <format>
#include <fstream>
#include <ios>
#include <string>
#include <system_error>
#include <utility>

#include "kay/core/File.h"
#include "kay/core/Log.h"

namespace kay
{
struct LogFile::Impl
{
    std::filesystem::path path;
    std::ofstream file;
    LogSinkId sinkId = 0;
    bool failed = false; // a write failed: the file is left as it is

    // Called under the logger mutex, one message at a time.
    static void receive(const LogRecord& record, void* userData)
    {
        Impl& impl = *static_cast<Impl*>(userData);
        if (impl.failed)
        {
            return;
        }
        const std::string line = formatLogLine(record) + '\n';
        impl.file.write(line.data(), static_cast<std::streamsize>(line.size()));
        impl.file.flush();
        if (!impl.file)
        {
            impl.failed = true;
            // From inside a sink this goes to stderr only.
            logError("Cannot write to the log file '{}': it stops here", toUtf8String(impl.path));
        }
    }
};

std::optional<LogFile> LogFile::open(const std::filesystem::path& path)
{
    std::error_code error;
    std::filesystem::rename(path, previousPath(path), error);
    if (error && error != std::errc::no_such_file_or_directory)
    {
        // The new log overwrites the previous one.
        logWarn("Cannot keep the previous log file '{}': {}", toUtf8String(path), error.message());
    }

    auto impl = std::make_unique<Impl>();
    impl->path = path;
    errno = 0;
    // Emptied, then opened again to append: what a CrashHandler writes at the end of the same file is not
    // written over by the threads that still log.
    impl->file.open(path, std::ios::binary | std::ios::trunc);
    if (impl->file.is_open())
    {
        impl->file.close();
        impl->file.open(path, std::ios::binary | std::ios::app);
    }
    if (!impl->file.is_open())
    {
        const int errorNumber = errno;
        logError("Cannot open the log file '{}': {}", toUtf8String(path),
                 errorNumber != 0 ? std::generic_category().message(errorNumber)
                                  : std::string("unknown error"));
        return std::nullopt;
    }

    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    const std::string header = std::format("Log opened on {:%Y-%m-%d %H:%M:%S} UTC\n", now);
    impl->file.write(header.data(), static_cast<std::streamsize>(header.size()));
    impl->file.flush();
    if (!impl->file)
    {
        logError("Cannot write to the log file '{}'", toUtf8String(path));
        return std::nullopt;
    }

    impl->sinkId = addLogSink(&Impl::receive, impl.get());
    if (impl->sinkId == 0)
    {
        logError("Cannot copy the log to '{}': all the log sinks are taken", toUtf8String(path));
        return std::nullopt;
    }
    return LogFile(std::move(impl));
}

LogFile::LogFile(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

LogFile::~LogFile()
{
    if (m_impl != nullptr)
    {
        removeLogSink(m_impl->sinkId);
    }
}

LogFile::LogFile(LogFile&& other) noexcept = default;

LogFile& LogFile::operator=(LogFile&& other) noexcept
{
    if (this != &other)
    {
        if (m_impl != nullptr)
        {
            removeLogSink(m_impl->sinkId);
        }
        m_impl = std::move(other.m_impl);
    }
    return *this;
}

const std::filesystem::path& LogFile::path() const
{
    return m_impl->path;
}

std::filesystem::path LogFile::previousPath(const std::filesystem::path& path)
{
    std::filesystem::path previous = path;
    previous += ".old";
    return previous;
}
} // namespace kay
