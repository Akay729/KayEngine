// SPDX-License-Identifier: MIT
#include "kay/core/File.h"

#include <cerrno>
#include <cstdint>
#include <fstream>
#include <ios>
#include <system_error>

#if defined(__linux__)
#    include <fcntl.h>
#    include <unistd.h>
#endif

#include "kay/core/Log.h"
#include "kay/core/Types.h"

namespace kay
{
namespace
{
// Initial buffer size when the size of the file cannot be queried up front.
constexpr usize kFallbackReadSize = 64 * 1024;

// Reason for a failed open. Streams do not report one, but the supported standard libraries open files
// through the C runtime, which sets errno.
std::string describeOpenError(int errorNumber)
{
    return errorNumber != 0 ? std::generic_category().message(errorNumber) : std::string("unknown error");
}

// Reads the whole file into `buffer` (std::string or std::vector<std::byte>). The file size is only a hint:
// reading goes on until EOF, so the file is read whole even if it changes, or is replaced, after the query.
template <typename Buffer>
bool readWholeFile(const std::filesystem::path& path, Buffer& buffer)
{
    errno = 0;
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open())
    {
        const int errorNumber = errno;
        logError("Cannot open '{}' for reading: {}", toUtf8String(path), describeOpenError(errorNumber));
        return false;
    }

    std::error_code sizeError;
    const std::uintmax_t sizeHint = std::filesystem::file_size(path, sizeError);
    // One byte more than expected, so that a file of the expected size reaches EOF in the first read.
    usize capacity = sizeError ? kFallbackReadSize : static_cast<usize>(sizeHint) + 1;
    usize length = 0;
    while (true)
    {
        buffer.resize(capacity);
        char* const destination = reinterpret_cast<char*>(buffer.data() + length);
        file.read(destination, static_cast<std::streamsize>(capacity - length));
        length += static_cast<usize>(file.gcount());
        if (!file)
        {
            break; // EOF (eofbit and failbit) or a read error (badbit)
        }
        capacity *= 2;
    }
    buffer.resize(length);

    if (file.bad())
    {
        logError("Error while reading '{}'", toUtf8String(path));
        return false;
    }
    return true;
}

// Waits until the data of a file is on the disk. Without it the disk may record the rename of
// replaceBinaryFile before the data: losing power between the two would leave an empty file in its place.
bool flushToDisk(const std::filesystem::path& path)
{
#if defined(__linux__)
    // Any descriptor of the file flushes what was written through the others.
    const int file = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    int errorNumber = file < 0 ? errno : 0;
    if (file >= 0)
    {
        // EINVAL: this file system has no way to do it (some network and FUSE ones).
        if (::fsync(file) != 0 && errno != EINVAL)
        {
            errorNumber = errno;
        }
        ::close(file);
    }
    if (errorNumber != 0)
    {
        logError("Cannot flush '{}' to the disk: {}", toUtf8String(path),
                 std::generic_category().message(errorNumber));
        return false;
    }
#else
    static_cast<void>(path); // FlushFileBuffers on Windows, with the port
#endif
    return true;
}
} // namespace

std::string toUtf8String(const std::filesystem::path& path)
{
    const std::u8string utf8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}

std::optional<std::vector<std::byte>> readBinaryFile(const std::filesystem::path& path)
{
    std::vector<std::byte> bytes;
    if (!readWholeFile(path, bytes))
    {
        return std::nullopt;
    }
    return bytes;
}

std::optional<std::string> readTextFile(const std::filesystem::path& path)
{
    std::string text;
    if (!readWholeFile(path, text))
    {
        return std::nullopt;
    }
    return text;
}

bool writeBinaryFile(const std::filesystem::path& path, std::span<const std::byte> data)
{
    errno = 0;
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file.is_open())
    {
        const int errorNumber = errno;
        logError("Cannot open '{}' for writing: {}", toUtf8String(path), describeOpenError(errorNumber));
        return false;
    }
    if (!data.empty())
    {
        file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    }
    // Close explicitly, so that a failure of the final flush (e.g. a full disk) is detected too.
    file.close();
    if (!file)
    {
        logError("Error while writing '{}'", toUtf8String(path));
        return false;
    }
    return true;
}

bool replaceBinaryFile(const std::filesystem::path& path, std::span<const std::byte> data)
{
    std::filesystem::path temporary = path;
    temporary += ".tmp";
    if (!writeBinaryFile(temporary, data))
    {
        std::error_code error;
        std::filesystem::remove(temporary, error); // what was written before the failure, if anything
        return false;
    }
    return replaceFile(path, temporary);
}

bool replaceFile(const std::filesystem::path& path, const std::filesystem::path& temporary)
{
    std::error_code error;
    if (!flushToDisk(temporary))
    {
        std::filesystem::remove(temporary, error);
        return false;
    }
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        logError("Cannot replace '{}': {}", toUtf8String(path), error.message());
        std::filesystem::remove(temporary, error);
        return false;
    }
    return true;
}
} // namespace kay
