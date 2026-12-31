// SPDX-License-Identifier: MIT
#include "kay/core/ReadOnlyFile.h"

#include <cerrno>
#include <system_error>
#include <utility>

#if defined(__linux__)
#    include <fcntl.h>
#    include <sys/stat.h>
#    include <unistd.h>
#else
#    include <fstream>
#    include <ios>
#endif

#include "kay/core/File.h"
#include "kay/core/Log.h"

namespace kay
{

ReadOnlyFile::ReadOnlyFile(std::filesystem::path path, int descriptor, u64 size)
    : m_path(std::move(path)), m_descriptor(descriptor), m_size(size)
{
}

ReadOnlyFile::~ReadOnlyFile()
{
#if defined(__linux__)
    if (m_descriptor >= 0)
    {
        ::close(m_descriptor);
    }
#endif
}

ReadOnlyFile::ReadOnlyFile(ReadOnlyFile&& other) noexcept
    : m_path(std::move(other.m_path)), m_descriptor(std::exchange(other.m_descriptor, -1)),
      m_size(std::exchange(other.m_size, 0))
{
}

ReadOnlyFile& ReadOnlyFile::operator=(ReadOnlyFile&& other) noexcept
{
    if (this != &other)
    {
        std::swap(m_path, other.m_path); // `other` closes the file that was here
        std::swap(m_descriptor, other.m_descriptor);
        std::swap(m_size, other.m_size);
    }
    return *this;
}

#if defined(__linux__)

std::optional<ReadOnlyFile> ReadOnlyFile::open(const std::filesystem::path& path)
{
    const auto refuse = [&path](int errorNumber) -> std::optional<ReadOnlyFile>
    {
        logError("Cannot open '{}' for reading: {}", toUtf8String(path),
                 std::generic_category().message(errorNumber));
        return std::nullopt;
    };
    const int descriptor = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (descriptor < 0)
    {
        return refuse(errno);
    }
    struct stat status{};
    const int errorNumber = ::fstat(descriptor, &status) != 0 ? errno
                            : S_ISREG(status.st_mode)         ? 0
                                                              : EINVAL; // a folder, a pipe
    if (errorNumber != 0)
    {
        ::close(descriptor);
        return refuse(errorNumber);
    }
    return ReadOnlyFile(path, descriptor, static_cast<u64>(status.st_size));
}

bool ReadOnlyFile::read(u64 offset, std::span<std::byte> bytes) const
{
    usize done = 0;
    int errorNumber = 0;
    while (done < bytes.size())
    {
        const ssize_t count = ::pread(m_descriptor, bytes.data() + done, bytes.size() - done,
                                      static_cast<off_t>(offset + done));
        if (count < 0 && errno == EINTR)
        {
            continue;
        }
        if (count <= 0)
        {
            errorNumber = count < 0 ? errno : 0;
            break;
        }
        done += static_cast<usize>(count);
    }
    if (done == bytes.size())
    {
        return true;
    }
    logError("Cannot read {} bytes from byte {} of '{}': {}", bytes.size(), offset, toUtf8String(m_path),
             errorNumber != 0 ? std::generic_category().message(errorNumber)
                              : std::string("the file ends before"));
    return false;
}

#else

std::optional<ReadOnlyFile> ReadOnlyFile::open(const std::filesystem::path& path)
{
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error)
    {
        logError("Cannot open '{}' for reading: {}", toUtf8String(path), error.message());
        return std::nullopt;
    }
    return ReadOnlyFile(path, -1, size);
}

bool ReadOnlyFile::read(u64 offset, std::span<std::byte> bytes) const
{
    std::ifstream file(m_path, std::ios::binary);
    file.seekg(static_cast<std::streamoff>(offset));
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!file)
    {
        logError("Cannot read {} bytes from byte {} of '{}'", bytes.size(), offset, toUtf8String(m_path));
        return false;
    }
    return true;
}

#endif

} // namespace kay
