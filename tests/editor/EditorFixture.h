// SPDX-License-Identifier: MIT
// An editor (tools/editor/src/, compiled into the tests) in a window of SDL's "offscreen" driver, and a
// content folder with a level to open: levels/scene.level.json, made of the scene of tests/import/data/.
#pragma once

#include <algorithm>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include <doctest/doctest.h>

#include "Cooker.h"
#include "Editor.h"
#include "LevelBake.h"
#include "LevelImporter.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/assets/CookedIndex.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/core/LogHistory.h"
#include "kay/core/Types.h"
#include "kay/io/FileSystem.h"
#include "kay/physics/PhysicsLibrary.h"
#include "kay/platform/Input.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/TexturePool.h"
#include "kay/scene/Level.h"
#include "rhi/PresentFixture.h"

namespace kay::tests
{

// The content folder, cooked.
struct EditorContent
{
    ExpectedErrors expectedErrors; // the test scene warns on purpose
    ScratchDirectory scratch{"kay-editor"};
    std::optional<JobSystem> jobs;
    physics::PhysicsLibrary physics; // for the shapes of the collisions, and for who plays
    io::FileSystem files;

    EditorContent()
    {
        JobSystemDesc jobsDesc;
        jobsDesc.threadCount = 3;
        jobs = JobSystem::create(jobsDesc);
        REQUIRE(jobs.has_value());
        std::error_code error;
        for (const std::string_view folder : {"scenes", "levels", "user"})
        {
            REQUIRE(std::filesystem::create_directories(scratch.path() / folder, error));
        }
        for (const std::string_view name : {"scene.gltf", "scene.bin", "rgba_2x2.png", "orange_16x8.jpg"})
        {
            REQUIRE(std::filesystem::copy_file(std::filesystem::path(KAY_TEST_DATA_DIR) / "import" / "data" /
                                                   name,
                                               scratch.path() / "scenes" / name, error));
        }
        cook::LevelImportOptions options;
        options.contentFolder = scratch.path();
        options.scene = "scenes/scene.gltf";
        options.level = "levels/scene.level.json";
        REQUIRE(cook::importLevel(options));
        cookAll();
        REQUIRE(files.mount("content", scratch.path()));
        REQUIRE(files.mount("editor", std::filesystem::path(KAY_TEST_DATA_DIR) / ".." / "content"));
        REQUIRE(files.mount("user", scratch.path() / "user", io::MountAccess::ReadWrite));
    }

    void cookAll()
    {
        cook::CookOptions options;
        options.contentFolder = scratch.path();
        options.cookedFolder = scratch.path() / assets::kCookedFolder;
        const std::optional<cook::CookReport> report = cook::cookContent(options, *jobs);
        REQUIRE(report.has_value());
        CHECK(report->failed == 0);
    }

    [[nodiscard]] editor::BakeTools bakeTools() const
    {
        return {KAY_COOK_COMMAND, KAY_BAKE_COMMAND, scratch.path()};
    }

    [[nodiscard]] std::filesystem::path levelPath() const
    {
        return scratch.path() / "levels" / "scene.level.json";
    }
};

// Members are destroyed in reverse order.
struct EditorFixture : EditorContent
{
    std::optional<LogHistory> log;
    PresentFixture present;
    std::unique_ptr<editor::Editor> editor;
    render::RenderGraph graph;
    std::optional<render::TexturePool> pool;

    explicit EditorFixture(bool remember = false)
    {
        log = LogHistory::create();
        REQUIRE(log.has_value());
        REQUIRE(present.create(false));
        pool.emplace(*present.device);
        editor = makeEditor(remember);
        REQUIRE(editor != nullptr);
    }

    [[nodiscard]] std::unique_ptr<editor::Editor> makeEditor(bool remember)
    {
        editor::EditorDesc desc;
        desc.device = &*present.device;
        desc.window = &*present.window;
        desc.files = &files;
        desc.jobs = &*jobs;
        desc.log = &*log;
        desc.shaderFolder = KAY_SHADER_DIR;
        desc.levelFolder = scratch.path() / "levels";
        desc.bakeTools = bakeTools();
        desc.remember = remember;
        return editor::Editor::create(desc);
    }

    // One iteration of the loop, as long as a step at 60 frames per second. `input` takes the place of that
    // of the window.
    void frame(const platform::Input* input = nullptr)
    {
        const platform::Input& used = input != nullptr ? *input : present.input;
        editor->update(used, 16'666'667);
        REQUIRE(present.beginFrame());
        graph.clear();
        const render::GraphTexture backbuffer = graph.importTexture(
            present.device->backbuffer(), rhi::TextureState::ColorAttachment, "Backbuffer");
        render::ImGuiFrameDesc desc;
        desc.displaySize = present.window->size();
        desc.pixelSize = present.window->pixelSize();
        REQUIRE(editor->addPasses(graph, backbuffer, used, desc));
        rhi::CommandList commands = present.device->commandList();
        REQUIRE(graph.execute(*pool, commands));
        present.device->endFrame();
        editor->endFrame(&graph);
    }

    void frames(u32 count)
    {
        for (u32 i = 0; i < count; ++i)
        {
            frame();
        }
    }

    [[nodiscard]] bool hasPass(std::string_view name) const
    {
        for (u32 pass = 0; pass < graph.passCount(); ++pass)
        {
            if (graph.passName(pass) == name)
            {
                return true;
            }
        }
        return false;
    }
};

} // namespace kay::tests
