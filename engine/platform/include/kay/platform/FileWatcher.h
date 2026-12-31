// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

#include "kay/core/Types.h"

namespace kay::platform
{

// Tells which files of a folder, and of the folders inside it, have changed: for the programs of who
// develops, which load again what an editor has just saved. The system calls it back, so an update costs
// nothing while nothing changes. Files and folders whose name starts with a dot do not count, nor does what
// is inside those folders; folders that are links are not followed. On Linux it is inotify; on the other
// systems there is none yet. Main thread only, like the rest of platform.
//
//     std::optional<FileWatcher> watcher = FileWatcher::create(contentFolder);
//     // at every iteration of the frame loop:
//     for (const std::filesystem::path& file : watcher->update()) { ... }
class FileWatcher
{
public:
    // The changes come out together once nothing has changed for this long: saving a file is often more than
    // one of them, such as writing another file and giving it the name of the first.
    static constexpr f64 kQuietMilliseconds = 200.0;
    // They come out after this long in any case, also when something never stops changing.
    static constexpr f64 kLongestMilliseconds = 2000.0;

    // nullopt, after logging why, when `folder` cannot be watched.
    [[nodiscard]] static std::optional<FileWatcher> create(const std::filesystem::path& folder);
    ~FileWatcher();
    FileWatcher(FileWatcher&& other) noexcept;
    FileWatcher& operator=(FileWatcher&& other) noexcept;
    FileWatcher(const FileWatcher&) = delete;
    FileWatcher& operator=(const FileWatcher&) = delete;

    // What has been created, written, renamed (both names) or deleted, each once, in order: paths inside the
    // folder. A folder that appears brings the files inside it, one that goes only itself. "." means that too
    // much has changed at once to say what. Empty while nothing has changed, or it is too early to say. Never
    // waits.
    [[nodiscard]] std::vector<std::filesystem::path> update();

private:
    struct Impl;
    explicit FileWatcher(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> m_impl;
};

} // namespace kay::platform
