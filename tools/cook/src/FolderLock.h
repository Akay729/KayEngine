// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <optional>

namespace kay::cook
{

// Keeps two kay-cook from writing the same folder at once, for example when two builds run together: the
// second one waits. The lock is on the file .lock of the folder, and the system takes it away when the
// process ends, however it ends.
class FolderLock
{
public:
    // Waits until the folder is free. nullopt (logged) when the file cannot be made or locked.
    [[nodiscard]] static std::optional<FolderLock> acquire(const std::filesystem::path& folder);
    ~FolderLock();
    FolderLock(FolderLock&& other) noexcept;
    FolderLock& operator=(FolderLock&& other) = delete;
    FolderLock(const FolderLock&) = delete;
    FolderLock& operator=(const FolderLock&) = delete;

private:
    explicit FolderLock(int file) : m_file(file) {}

    int m_file = -1;
};

} // namespace kay::cook
