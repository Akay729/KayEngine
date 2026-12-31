// SPDX-License-Identifier: MIT
#include "kay/platform/FileWatcher.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#if defined(__linux__)
#    include <sys/inotify.h>
#    include <unistd.h>
#endif

#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Time.h"

namespace kay::platform
{

#if defined(__linux__)

namespace
{

// IN_MODIFY too: a file that takes long to write is not quiet until it is whole.
constexpr u32 kEvents = IN_CREATE | IN_CLOSE_WRITE | IN_MODIFY | IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE;

[[nodiscard]] bool isInside(const std::filesystem::path& path, const std::filesystem::path& folder)
{
    return std::mismatch(folder.begin(), folder.end(), path.begin(), path.end()).first == folder.end();
}

} // namespace

struct FileWatcher::Impl
{
    std::filesystem::path root;
    int queue = -1;                               // of inotify
    std::map<int, std::filesystem::path> folders; // by their watch; paths inside the root, which is empty
    std::set<std::filesystem::path> changed;
    Stopwatch sinceFirst; // of the changes
    Stopwatch sinceLast;
    bool saidTooMany = false;

    ~Impl()
    {
        if (queue >= 0)
        {
            ::close(queue); // and the watches with it
        }
    }

    // Watches `folder`, a path inside the root, and the folders inside it. With `report`, the files that are
    // already there count as changed. False when `folder` itself cannot be watched, with the reason in errno.
    bool addFolder(const std::filesystem::path& folder, bool report)
    {
        const std::filesystem::path path = folder.empty() ? root : root / folder;
        const int watch = ::inotify_add_watch(queue, path.c_str(), kEvents | IN_ONLYDIR);
        if (watch < 0)
        {
            const int reason = errno;
            if (reason == ENOSPC && !std::exchange(saidTooMany, true))
            {
                logWarn("Some folders of '{}' are not watched: the system allows no more "
                        "(fs.inotify.max_user_watches)",
                        toUtf8String(root));
            }
            errno = reason;
            return false; // often one that is already gone
        }
        folders.insert_or_assign(watch, folder);
        std::error_code error;
        std::filesystem::directory_iterator entry(path, error);
        for (; !error && entry != std::filesystem::directory_iterator(); entry.increment(error))
        {
            const std::filesystem::path name = entry->path().filename();
            if (name.native().starts_with('.'))
            {
                continue;
            }
            std::error_code ignored;
            if (entry->is_directory(ignored) && !entry->is_symlink(ignored))
            {
                static_cast<void>(addFolder(folder / name, report));
            }
            else if (report)
            {
                changed.insert(folder / name);
            }
        }
        return true;
    }

    // Stops watching `folder` and those inside it, which have gone elsewhere with their watches.
    void removeFolder(const std::filesystem::path& folder)
    {
        for (auto watched = folders.begin(); watched != folders.end();)
        {
            if (isInside(watched->second, folder))
            {
                ::inotify_rm_watch(queue, watched->first);
                watched = folders.erase(watched);
            }
            else
            {
                ++watched;
            }
        }
    }

    void takeEvent(const inotify_event& event, std::string_view name)
    {
        if ((event.mask & IN_Q_OVERFLOW) != 0)
        {
            // Events were lost, those of new folders perhaps: watching a folder again changes nothing.
            changed.insert(".");
            static_cast<void>(addFolder({}, false));
            return;
        }
        const auto folder = folders.find(event.wd);
        if (folder == folders.end())
        {
            return; // of a folder that removeFolder has let go
        }
        if ((event.mask & IN_IGNORED) != 0)
        {
            folders.erase(folder); // deleted
            return;
        }
        if (name.empty() || name.starts_with('.'))
        {
            return;
        }
        const std::filesystem::path path = folder->second / name;
        if ((event.mask & IN_ISDIR) == 0)
        {
            changed.insert(path);
        }
        else if ((event.mask & (IN_CREATE | IN_MOVED_TO)) != 0)
        {
            static_cast<void>(addFolder(path, true));
        }
        else if ((event.mask & (IN_MOVED_FROM | IN_DELETE)) != 0)
        {
            removeFolder(path);
            changed.insert(path);
        }
    }

    // Takes the events that are waiting. True when there was any.
    bool takeEvents()
    {
        bool any = false;
        alignas(inotify_event) std::array<char, 16384> buffer;
        while (true)
        {
            const ssize_t size = ::read(queue, buffer.data(), buffer.size());
            if (size < 0 && errno == EINTR)
            {
                continue;
            }
            if (size <= 0)
            {
                return any; // EAGAIN: no more for now
            }
            any = true;
            for (usize at = 0; at < static_cast<usize>(size);)
            {
                inotify_event event{};
                std::memcpy(&event, buffer.data() + at, sizeof(event));
                // Padded with zeros to event.len.
                const char* const name = buffer.data() + at + sizeof(event);
                takeEvent(event, event.len > 0 ? std::string_view(name, ::strnlen(name, event.len))
                                               : std::string_view());
                at += sizeof(event) + event.len;
            }
        }
    }
};

std::optional<FileWatcher> FileWatcher::create(const std::filesystem::path& folder)
{
    auto impl = std::make_unique<Impl>();
    impl->root = folder;
    impl->queue = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (impl->queue < 0 || !impl->addFolder({}, false))
    {
        logError("Cannot watch the folder '{}': {}", toUtf8String(folder),
                 std::generic_category().message(errno));
        return std::nullopt;
    }
    return FileWatcher(std::move(impl));
}

std::vector<std::filesystem::path> FileWatcher::update()
{
    KAY_ASSERT(m_impl != nullptr);
    Impl& impl = *m_impl;
    const bool wasQuiet = impl.changed.empty();
    if (impl.takeEvents())
    {
        impl.sinceLast.reset();
        if (wasQuiet)
        {
            impl.sinceFirst.reset();
        }
    }
    if (impl.changed.empty() || (impl.sinceLast.elapsedMilliseconds() < kQuietMilliseconds &&
                                 impl.sinceFirst.elapsedMilliseconds() < kLongestMilliseconds))
    {
        return {};
    }
    std::vector<std::filesystem::path> files(impl.changed.begin(), impl.changed.end());
    impl.changed.clear();
    return files;
}

#else

struct FileWatcher::Impl
{
};

std::optional<FileWatcher> FileWatcher::create(const std::filesystem::path& folder)
{
    // ReadDirectoryChangesW on Windows, with the port.
    logWarn("The folder '{}' is not watched: this system has no FileWatcher yet", toUtf8String(folder));
    return std::nullopt;
}

std::vector<std::filesystem::path> FileWatcher::update()
{
    return {};
}

#endif

FileWatcher::FileWatcher(std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

FileWatcher::~FileWatcher() = default;

FileWatcher::FileWatcher(FileWatcher&& other) noexcept = default;

FileWatcher& FileWatcher::operator=(FileWatcher&& other) noexcept = default;

} // namespace kay::platform
