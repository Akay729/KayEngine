// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"

namespace kay::io
{

enum class MountAccess : u8
{
    ReadOnly,
    ReadWrite,
};

struct FileInfo
{
    bool isDirectory = false;
    u64 size = 0; // in bytes; 0 for a directory
    std::filesystem::file_time_type modified;
};

struct DirectoryEntry
{
    std::string name; // UTF-8, without the folder
    bool isDirectory = false;
};

// The files of a program under logical paths, such as "content:/scenes/room.gltf" or "user:/settings.json":
// the name of a mount, ":/", and the path inside it. The program owns the file system and decides which
// folder is behind each name, so the code that reads a file does not know where it lies on the disk.
//
//     FileSystem files;
//     files.mount("content", platform->basePath() / "content");
//     files.mount("user", platform->userDataPath(), MountAccess::ReadWrite);
//     std::optional<std::vector<std::byte>> bytes = files.readFile("content:/textures/wall.png");
//
// Paths are UTF-8, use "/" on every system, and tell upper from lower case where the disk does. "." and ".."
// work, but ".." cannot leave the mount: such a path is refused. A symbolic link inside a mounted folder is
// followed wherever it leads.
//
// Every failure is logged as an Error, except for a missing file in `info`. Mount everything first; then any
// thread can call the other functions, several at once.
class FileSystem
{
public:
    // Puts `folder`, which must exist, behind `name`: lower-case letters, digits, '-' and '_', not mounted
    // yet (assert). False (logged) when the folder is not there.
    [[nodiscard]] bool mount(std::string_view name, const std::filesystem::path& folder,
                             MountAccess access = MountAccess::ReadOnly);

    // The whole file.
    [[nodiscard]] std::optional<std::vector<std::byte>> readFile(std::string_view path) const;
    [[nodiscard]] std::optional<std::string> readText(std::string_view path) const;
    // `size` bytes from `offset`. Fewer than that in the file is a failure.
    [[nodiscard]] std::optional<std::vector<std::byte>> readRange(std::string_view path, u64 offset,
                                                                  usize size) const;
    // nullopt when there is nothing at `path`, which is not logged: this is how to ask whether a file exists.
    [[nodiscard]] std::optional<FileInfo> info(std::string_view path) const;
    // What a folder holds, sorted by name; not what its folders hold.
    [[nodiscard]] std::optional<std::vector<DirectoryEntry>> listDirectory(std::string_view path) const;

    // Writes a file, creating its folders, in a mount with MountAccess::ReadWrite. The file changes all at
    // once or not at all, even if the machine loses power halfway (replaceBinaryFile). It waits for the disk:
    // a few milliseconds on an SSD.
    [[nodiscard]] bool writeFileAtomic(std::string_view path, std::span<const std::byte> data) const;
    [[nodiscard]] bool writeTextAtomic(std::string_view path, std::string_view text) const;

    // Where `path` is on the disk, whether or not something is there: for the code that wants a real path.
    [[nodiscard]] std::optional<std::filesystem::path> nativePath(std::string_view path) const;

private:
    struct Mount
    {
        std::string name;
        std::filesystem::path folder;
        MountAccess access = MountAccess::ReadOnly;
    };

    struct Location
    {
        const Mount* mount = nullptr;
        std::filesystem::path path;
    };

    // Finds the mount of `path` and its place on the disk; nullopt (logged) for a path that is not valid.
    [[nodiscard]] std::optional<Location> locate(std::string_view path) const;

    std::vector<Mount> m_mounts;
};

} // namespace kay::io
