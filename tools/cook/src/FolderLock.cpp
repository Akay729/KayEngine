// SPDX-License-Identifier: MIT
#include "FolderLock.h"

#include <cerrno>
#include <system_error>
#include <utility>

#if defined(__linux__)
#    include <fcntl.h>
#    include <sys/file.h>
#    include <unistd.h>
#endif

#include "kay/core/File.h"
#include "kay/core/Log.h"

namespace kay::cook
{

std::optional<FolderLock> FolderLock::acquire(const std::filesystem::path& folder)
{
#if defined(__linux__)
    const std::filesystem::path path = folder / ".lock";
    const int file = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (file < 0)
    {
        logError("Cannot open '{}': {}", toUtf8String(path), std::generic_category().message(errno));
        return std::nullopt;
    }
    if (::flock(file, LOCK_EX | LOCK_NB) == 0)
    {
        return FolderLock(file);
    }
    if (errno == EWOULDBLOCK)
    {
        logInfo("Another kay-cook is writing '{}': waiting for it", toUtf8String(folder));
        int result = 0;
        do
        {
            result = ::flock(file, LOCK_EX);
        } while (result != 0 && errno == EINTR);
        if (result == 0)
        {
            return FolderLock(file);
        }
    }
    logError("Cannot lock '{}': {}", toUtf8String(path), std::generic_category().message(errno));
    ::close(file);
    return std::nullopt;
#else
    static_cast<void>(folder); // LockFileEx on Windows, with the port
    return FolderLock(-1);
#endif
}

FolderLock::~FolderLock()
{
#if defined(__linux__)
    if (m_file >= 0)
    {
        ::close(m_file); // which unlocks it
    }
#endif
}

FolderLock::FolderLock(FolderLock&& other) noexcept : m_file(std::exchange(other.m_file, -1)) {}

} // namespace kay::cook
