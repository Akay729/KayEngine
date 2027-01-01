// SPDX-License-Identifier: MIT
// A content folder for the tests of kay-cook and of what comes after it: the glTF scene of
// tests/import/data/, an image, and a level made of the scene.
#pragma once

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Cooker.h"
#include "LevelImporter.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/CookedIndex.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/io/FileSystem.h"
#include "kay/physics/PhysicsLibrary.h"
#include "kay/scene/Level.h"

namespace kay::tests
{

// A content folder with the files of tests/import/data/: scenes/scene.gltf with its buffer and its images,
// and textures/alone.png, which no scene uses.
class Content
{
public:
    Content() : m_scratch("kay-cook")
    {
        for (const std::string_view name : {"scene.gltf", "scene.bin", "rgba_2x2.png", "orange_16x8.jpg"})
        {
            copy(name, std::string("scenes/") + std::string(name));
        }
        copy("rgba_2x2.png", "textures/alone.png");
        REQUIRE(m_files.mount("content", folder()));
    }

    [[nodiscard]] std::filesystem::path folder() const { return m_scratch.path(); }
    [[nodiscard]] std::filesystem::path cookedFolder() const { return folder() / assets::kCookedFolder; }
    [[nodiscard]] const io::FileSystem& files() const { return m_files; }

    void copy(std::string_view testFile, std::string_view path) const
    {
        const std::filesystem::path target = folder() / path;
        std::error_code error;
        std::filesystem::create_directories(target.parent_path(), error);
        const std::filesystem::path source =
            std::filesystem::path(KAY_TEST_DATA_DIR) / "import" / "data" / testFile;
        REQUIRE(std::filesystem::copy_file(source, target, std::filesystem::copy_options::overwrite_existing,
                                           error));
    }

    void write(std::string_view path, std::string_view text) const
    {
        REQUIRE(writeBinaryFile(folder() / path, std::as_bytes(std::span(text))));
    }

    [[nodiscard]] std::string read(std::string_view path) const
    {
        return readTextFile(folder() / path).value_or("");
    }

    void remove(std::string_view path) const
    {
        std::error_code error;
        REQUIRE(std::filesystem::remove(folder() / path, error));
    }

    // Changes a setting in the .meta of `source`, which must have it.
    void set(std::string_view source, std::string_view from, std::string_view to) const
    {
        const std::string path = std::string(source) + ".meta";
        std::string meta = read(path);
        const usize at = meta.find(from);
        REQUIRE(at != std::string::npos);
        write(path, meta.replace(at, from.size(), to));
    }

    // Cooks, without the warnings that the test scene makes on purpose.
    [[nodiscard]] kay::cook::CookReport cook(bool force = false,
                                             const std::filesystem::path& package = {}) const
    {
        const ExpectedErrors expectedErrors;
        JobSystemDesc jobsDesc;
        jobsDesc.threadCount = 3;
        std::optional<JobSystem> jobs = JobSystem::create(jobsDesc);
        REQUIRE(jobs.has_value());
        kay::cook::CookOptions options;
        options.contentFolder = folder();
        options.cookedFolder = cookedFolder();
        options.package = package;
        options.force = force;
        const physics::PhysicsLibrary physics;
        const std::optional<kay::cook::CookReport> report = kay::cook::cookContent(options, *jobs);
        REQUIRE(report.has_value());
        return *report;
    }

    [[nodiscard]] assets::CookedIndex index() const
    {
        std::optional<assets::CookedIndex> index = assets::CookedIndex::load(m_files, "content:/.cooked");
        REQUIRE(index.has_value());
        return std::move(*index);
    }

    // The cooked files that are in the folder.
    [[nodiscard]] std::vector<std::string> cookedFiles() const
    {
        std::vector<std::string> names;
        for (const io::DirectoryEntry& entry :
             m_files.listDirectory("content:/.cooked").value_or(std::vector<io::DirectoryEntry>{}))
        {
            if (entry.name.find(".k") != std::string::npos)
            {
                names.push_back(entry.name);
            }
        }
        return names;
    }

private:
    ScratchDirectory m_scratch;
    io::FileSystem m_files;
};

// Makes content/levels/scene.level.json of scenes/scene.gltf.
[[nodiscard]] inline bool importTestLevel(const Content& content, bool replace = false)
{
    const ExpectedErrors expectedErrors; // the test scene warns on purpose
    cook::LevelImportOptions options;
    options.contentFolder = content.folder();
    options.scene = "scenes/scene.gltf";
    options.replace = replace;
    return cook::importLevel(options);
}

inline constexpr std::string_view kLevelPath = "levels/scene.level.json";

[[nodiscard]] inline std::optional<scene::Level> sourceLevel(const Content& content)
{
    return scene::levelFromText(content.read(kLevelPath), kLevelPath);
}

inline void saveLevel(const Content& content, const scene::Level& level)
{
    const std::optional<std::string> text = scene::levelToText(level);
    REQUIRE(text.has_value());
    content.write(kLevelPath, *text);
}

} // namespace kay::tests
