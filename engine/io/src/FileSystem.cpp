// SPDX-License-Identifier: MIT
#include "kay/io/FileSystem.h"

#include <algorithm>
#include <fstream>
#include <ios>
#include <limits>
#include <system_error>
#include <utility>

#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"

namespace kay::io
{
namespace
{

[[nodiscard]] bool isMountName(std::string_view name)
{
    return !name.empty() && std::all_of(name.begin(), name.end(),
                                        [](char character)
                                        {
                                            return (character >= 'a' && character <= 'z') ||
                                                   (character >= '0' && character <= '9') ||
                                                   character == '-' || character == '_';
                                        });
}

[[nodiscard]] std::filesystem::path pathFromUtf8(std::string_view text)
{
    return std::filesystem::path(
        std::u8string_view(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

} // namespace

bool FileSystem::mount(std::string_view name, const std::filesystem::path& folder, MountAccess access)
{
    KAY_ASSERT_MSG(isMountName(name), "FileSystem::mount: '{}' is not a valid name", name);
    KAY_ASSERT_MSG(std::none_of(m_mounts.begin(), m_mounts.end(),
                                [name](const Mount& mount) { return mount.name == name; }),
                   "FileSystem::mount: '{}' is already mounted", name);
    // Absolute, so that it stays the same if the program changes its working directory.
    std::error_code error;
    std::filesystem::path absolute = std::filesystem::absolute(folder, error);
    if (error || !std::filesystem::is_directory(absolute, error))
    {
        logError("Cannot mount '{}' as {}:/: {}", toUtf8String(folder), name,
                 error ? error.message() : std::string("it is not a folder"));
        return false;
    }
    m_mounts.push_back(Mount{std::string(name), std::move(absolute), access});
    return true;
}

std::optional<FileSystem::Location> FileSystem::locate(std::string_view path) const
{
    const usize colon = path.find(":/");
    if (colon == std::string_view::npos)
    {
        logError("'{}' is not a path of the file system: it needs a mount, as in content:/file", path);
        return std::nullopt;
    }
    const std::string_view name = path.substr(0, colon);
    const auto mount = std::find_if(m_mounts.begin(), m_mounts.end(),
                                    [name](const Mount& candidate) { return candidate.name == name; });
    if (mount == m_mounts.end())
    {
        logError("'{}': nothing is mounted as {}:/", path, name);
        return std::nullopt;
    }

    std::string_view rest = path.substr(colon + 2);
    // On Windows a backslash separates folders and a colon follows a drive: either could leave the mount.
    // They are refused everywhere, so that a path good on one system is good on the others.
    if (rest.find_first_of(std::string_view("\\:\0", 3)) != std::string_view::npos)
    {
        logError("'{}': a path cannot contain a backslash, a colon or a null character", path);
        return std::nullopt;
    }
    std::vector<std::string_view> parts;
    while (!rest.empty())
    {
        const usize slash = rest.find('/');
        const std::string_view part = rest.substr(0, slash);
        rest = slash == std::string_view::npos ? std::string_view() : rest.substr(slash + 1);
        if (part.empty() || part == ".")
        {
            continue;
        }
        if (part != "..")
        {
            parts.push_back(part);
            continue;
        }
        if (parts.empty())
        {
            logError("'{}' goes out of {}:/", path, name);
            return std::nullopt;
        }
        parts.pop_back();
    }

    Location location{&*mount, mount->folder};
    for (const std::string_view part : parts)
    {
        location.path /= pathFromUtf8(part);
    }
    return location;
}

std::optional<std::vector<std::byte>> FileSystem::readFile(std::string_view path) const
{
    const std::optional<Location> location = locate(path);
    return location ? readBinaryFile(location->path) : std::nullopt;
}

std::optional<std::string> FileSystem::readText(std::string_view path) const
{
    const std::optional<Location> location = locate(path);
    return location ? readTextFile(location->path) : std::nullopt;
}

std::optional<std::vector<std::byte>> FileSystem::readRange(std::string_view path, u64 offset,
                                                            usize size) const
{
    const std::optional<Location> location = locate(path);
    if (!location)
    {
        return std::nullopt;
    }
    std::error_code error;
    const std::uintmax_t fileSize = std::filesystem::file_size(location->path, error);
    if (error)
    {
        logError("Cannot read '{}': {}", path, error.message());
        return std::nullopt;
    }
    // Checked before allocating: a wrong size, from a damaged index, must not take all the memory.
    if (offset > fileSize || size > fileSize - offset)
    {
        logError("Cannot read {} bytes from byte {} of '{}', which has {}", size, offset, path, fileSize);
        return std::nullopt;
    }
    std::vector<std::byte> bytes(size);
    std::ifstream file(location->path, std::ios::binary);
    file.seekg(static_cast<std::streamoff>(offset));
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    if (!file || static_cast<usize>(file.gcount()) != size)
    {
        logError("Error while reading {} bytes from byte {} of '{}'", size, offset, path);
        return std::nullopt;
    }
    return bytes;
}

std::optional<FileInfo> FileSystem::info(std::string_view path) const
{
    const std::optional<Location> location = locate(path);
    if (!location)
    {
        return std::nullopt;
    }
    std::error_code error;
    const std::filesystem::file_status status = std::filesystem::status(location->path, error);
    if (status.type() == std::filesystem::file_type::not_found)
    {
        return std::nullopt;
    }
    FileInfo info;
    info.isDirectory = std::filesystem::is_directory(status);
    if (!error && !info.isDirectory)
    {
        info.size = std::filesystem::file_size(location->path, error);
    }
    if (!error)
    {
        info.modified = std::filesystem::last_write_time(location->path, error);
    }
    if (error)
    {
        logError("Cannot look at '{}': {}", path, error.message());
        return std::nullopt;
    }
    return info;
}

std::optional<std::vector<DirectoryEntry>> FileSystem::listDirectory(std::string_view path) const
{
    const std::optional<Location> location = locate(path);
    if (!location)
    {
        return std::nullopt;
    }
    std::vector<DirectoryEntry> entries;
    std::error_code error;
    std::filesystem::directory_iterator entry(location->path, error);
    const std::filesystem::directory_iterator end;
    while (!error && entry != end)
    {
        std::error_code ignored; // a link that leads nowhere is not a folder
        entries.push_back({toUtf8String(entry->path().filename()), entry->is_directory(ignored)});
        entry.increment(error);
    }
    if (error)
    {
        logError("Cannot list '{}': {}", path, error.message());
        return std::nullopt;
    }
    std::sort(entries.begin(), entries.end(),
              [](const DirectoryEntry& a, const DirectoryEntry& b) { return a.name < b.name; });
    return entries;
}

bool FileSystem::writeFileAtomic(std::string_view path, std::span<const std::byte> data) const
{
    const std::optional<Location> location = locate(path);
    if (!location)
    {
        return false;
    }
    if (location->mount->access != MountAccess::ReadWrite)
    {
        logError("Cannot write '{}': {}:/ is mounted to be read only", path, location->mount->name);
        return false;
    }
    std::error_code error;
    std::filesystem::create_directories(location->path.parent_path(), error);
    if (error)
    {
        logError("Cannot create the folder of '{}': {}", path, error.message());
        return false;
    }
    return replaceBinaryFile(location->path, data);
}

bool FileSystem::writeTextAtomic(std::string_view path, std::string_view text) const
{
    return writeFileAtomic(path, std::as_bytes(std::span(text)));
}

std::optional<std::filesystem::path> FileSystem::nativePath(std::string_view path) const
{
    std::optional<Location> location = locate(path);
    if (!location)
    {
        return std::nullopt;
    }
    return std::move(location->path);
}

} // namespace kay::io
