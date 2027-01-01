// SPDX-License-Identifier: MIT
// The lightmaps in the editor: kay-bake and kay-cook that run beside it, and what they make in the 3D view.
// On a GPU without ray queries kay-bake fails, and the tests check how.
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h> // to take a widget by its id

#include "BakeCommand.h"
#include "LevelBake.h"
#include "ScopedLogLevel.h"
#include "cook/TestLightmaps.h"
#include "editor/EditorFixture.h"
#include "kay/assets/CookedIndex.h"
#include "kay/assets/Lightmaps.h"
#include "kay/core/File.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/import/LightmapFile.h"
#include "kay/math/Math.h"
#include "kay/scene/Components.h"
#include "kay/scene/Level.h"
#include "kay/scene/World.h"
#include "scene/TestProbes.h"

namespace
{

using kay::u32;
using kay::usize;
using kay::editor::BakeProgress;
using kay::editor::lastBakeProgress;
using kay::editor::LevelBake;
using kay::math::Vec3;
using kay::scene::Level;
using kay::scene::LevelNode;
using kay::tests::EditorContent;
using kay::tests::EditorFixture;
using State = LevelBake::State;

constexpr const char* kLevel = "levels/scene.level.json";
constexpr kay::f64 kTimeoutSeconds = 120.0;

// Goes on until it ends, one way or the other: the states that it goes through.
[[nodiscard]] std::vector<State> runToTheEnd(LevelBake& bake)
{
    std::vector<State> states{bake.state()};
    const kay::Stopwatch stopwatch;
    while (bake.isRunning())
    {
        REQUIRE(stopwatch.elapsedSeconds() < kTimeoutSeconds);
        const bool ready = bake.update();
        CHECK(ready == (bake.state() == State::Done));
        if (bake.state() != states.back())
        {
            states.push_back(bake.state());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return states;
}

// Whether the lightmaps are there; otherwise the GPU has no ray queries, and nothing else is wrong.
[[nodiscard]] bool isDone(const LevelBake& bake)
{
    if (bake.state() == State::Done)
    {
        CHECK(bake.errors().empty());
        return true;
    }
    CAPTURE(bake.errors());
    CHECK((bake.state() == State::Failed));
    CHECK(bake.errors().find("no ray queries") != std::string::npos);
    MESSAGE("no ray queries: only the failure is checked");
    return false;
}

[[nodiscard]] kay::assets::Lightmaps cookedLightmaps(const EditorContent& content)
{
    const auto index = kay::assets::CookedIndex::load(content.files, "content:/.cooked");
    REQUIRE(index.has_value());
    REQUIRE(index->find(kLevel) != nullptr);
    const auto lightmaps =
        kay::assets::openCookedLightmaps(content.files, "content:/.cooked", index->find(kLevel)->guid);
    REQUIRE(lightmaps.has_value());
    return *lightmaps;
}

// An editor with the level of the tests, in which nothing moves.
struct BakeFixture : EditorFixture
{
    BakeFixture()
    {
        REQUIRE(editor->openLevel(levelPath()));
        Level still = editor->document().level();
        for (LevelNode& node : still.nodes)
        {
            node.mass = 0.0f;
        }
        if (editor->document().change(still, "Let nothing move"))
        {
            REQUIRE(editor->saveLevel());
        }
        cookAll();
        frames(3);
    }

    // Puts black lightmaps beside the level, as kay-bake would, and in the cooked files.
    void addLightmaps()
    {
        auto baked = kay::tests::testLightmaps(files, editor->document().level());
        REQUIRE_FALSE(baked.places.empty());
        baked.probes = kay::tests::openProbes({Vec3(-1.0f), Vec3(1.0f)}, {2, 2, 2},
                                              [](const Vec3&) { return Vec3(1.0f); });
        baked.reflections.push_back(kay::tests::testReflection(Vec3(0.0f)));
        REQUIRE(kay::import::writeLightmapFile(scratch.path() / kay::import::lightmapFilePath(kLevel), baked,
                                               *jobs));
        cookAll();
    }

    [[nodiscard]] u32 lightmapOf(const kay::scene::Scene& scene, kay::scene::Entity entity) const
    {
        const auto* const mesh = scene.world().get<kay::scene::MeshInstance>(entity);
        return mesh != nullptr ? mesh->lightmap() : 0;
    }
    [[nodiscard]] u32 lightmapOf(u32 node) const
    {
        const kay::editor::LevelScene& scene = editor->levelScene();
        return lightmapOf(scene.scene(), scene.entity(node));
    }

    // As the keyboard does, in the window "Lightmaps".
    void push(const char* button)
    {
        ImGui::SetWindowFocus("Lightmaps"); // in front of those that are in the same place
        frames(2);
        const ImGuiWindow* const window = ImGui::FindWindowByName("Lightmaps");
        REQUIRE(window != nullptr);
        ImGui::ActivateItemByID(ImHashStr(button, 0, window->ID));
        frames(3);
    }
    void waitForBake()
    {
        const kay::Stopwatch stopwatch;
        while (editor->bake().isRunning())
        {
            REQUIRE(stopwatch.elapsedSeconds() < kTimeoutSeconds);
            frame();
        }
        frame();
    }
};

} // namespace

TEST_CASE("editor::lastBakeProgress: it reads the last whole line that kay-bake has written")
{
    CHECK_FALSE(lastBakeProgress("").has_value());
    CHECK_FALSE(lastBakeProgress("[0.1] [info ] progress 0.5 2.0 is not a line of it\n").has_value());
    CHECK_FALSE(lastBakeProgress("progress 0.5 2.0").has_value()); // not whole yet
    CHECK_FALSE(lastBakeProgress("progress\nprogress 0.5\nprogress one 2\n").has_value());

    std::string output = kay::bake::progressLine(0.25f, 90.0);
    std::optional<BakeProgress> progress = lastBakeProgress(output);
    REQUIRE(progress.has_value());
    CHECK(progress->done == doctest::Approx(0.25));
    CHECK(progress->secondsLeft == doctest::Approx(90.0));

    output += "[10.0] [info ] Page 1 of 1, 50%: about 60 s to go\n" + kay::bake::progressLine(0.5f, 60.0) +
              "[10.1] [info ] something else\nprogress 0.7";
    progress = lastBakeProgress(output);
    REQUIRE(progress.has_value());
    CHECK(progress->done == doctest::Approx(0.5));
    CHECK(progress->secondsLeft == doctest::Approx(60.0));
}

TEST_CASE("editor::LevelBake: from the file of a level to the lightmaps of the game")
{
    const EditorContent content;
    LevelBake bake;
    CHECK((bake.state() == State::Idle));
    CHECK_FALSE(bake.update());
    bake.start(content.bakeTools(), kLevel, 2);
    REQUIRE(bake.isRunning());
    const std::vector<State> states = runToTheEnd(bake);
    CHECK(bake.seconds() > 0.0);
    CHECK_FALSE(bake.progress().has_value());
    std::error_code error;
    const bool hasFile =
        std::filesystem::exists(content.scratch.path() / kay::import::lightmapFilePath(kLevel), error);
    if (isDone(bake))
    {
        CHECK((states == std::vector{State::Preparing, State::Baking, State::Finishing, State::Done}));
        CHECK(hasFile);
        CHECK_FALSE(cookedLightmaps(content).isEmpty());
    }
    else
    {
        CHECK((states == std::vector{State::Preparing, State::Baking, State::Failed}));
        CHECK(bake.errors().find("[info ]") == std::string::npos); // what went wrong, and not all the rest
        CHECK_FALSE(hasFile);
    }
}

TEST_CASE("editor::LevelBake: it stops when it is cancelled, or a program is not there")
{
    const EditorContent content;
    LevelBake bake;
    bake.cancel(); // nothing
    CHECK((bake.state() == State::Idle));
    bake.start(content.bakeTools(), kLevel, 65536); // hours of work
    REQUIRE(bake.isRunning());
    const kay::Stopwatch stopwatch;
    while (bake.state() == State::Preparing && stopwatch.elapsedSeconds() < kTimeoutSeconds)
    {
        (void)bake.update();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    REQUIRE((bake.state() == State::Baking));
    bake.cancel();
    CHECK((bake.state() == State::Cancelled));
    CHECK_FALSE(bake.isRunning());
    CHECK_FALSE(bake.update());
    CHECK(cookedLightmaps(content).isEmpty());

    const kay::tests::ExpectedErrors expectedErrors;
    kay::editor::BakeTools tools = content.bakeTools();
    tools.cooker = content.scratch.path() / "no-such-program";
    bake.start(tools, kLevel, 2);
    CHECK((bake.state() == State::Failed));
    CHECK(bake.errors().find("no-such-program") != std::string::npos);
    // A level that is not there: kay-bake says it.
    bake.start(content.bakeTools(), "levels/none.level.json", 2);
    REQUIRE(bake.isRunning());
    CHECK((runToTheEnd(bake).back() == State::Failed));
    CHECK(bake.errors().find("levels/none.level.json") != std::string::npos);
}

TEST_CASE("editor::LightmapLibrary: the objects of a level have the lightmaps of their meshes")
{
    BakeFixture fixture;
    CHECK(fixture.editor->lightmaps().objectCount() == 0);
    fixture.addLightmaps();
    REQUIRE(fixture.editor->openLevel(fixture.levelPath()));
    fixture.frames(3);
    const kay::assets::Lightmaps lightmaps = cookedLightmaps(fixture);
    REQUIRE(lightmaps.places.size() >= 2);
    CHECK(fixture.editor->lightmaps().objectCount() == lightmaps.places.size());
    CHECK(fixture.editor->lightmaps().pageCount() == 1);
    CHECK_FALSE(fixture.editor->lightmaps().light().lightmaps().isEmpty());
    for (const kay::assets::LightmapPlace& place : lightmaps.places)
    {
        CHECK(fixture.lightmapOf(place.node) == place.node);
    }

    // The probes are there to be seen, each as a sphere.
    CHECK(fixture.editor->lightmaps().light().probes().probes.size() == 8);
    const u32 meshes = fixture.editor->library().assets().meshCount();
    fixture.editor->preferences().probes = true;
    fixture.frames(2);
    CHECK(fixture.editor->library().assets().meshCount() == meshes + 1);
    CHECK(fixture.editor->lightmaps().light().reflectionProbes().probes.size() == 1);
    fixture.editor->preferences().reflections = true;
    fixture.frames(2);
    CHECK(fixture.editor->library().assets().meshCount() == meshes + 2);

    // With the mesh of another it goes without, until it has its own again.
    const Level original = fixture.editor->document().level();
    const u32 node = lightmaps.places.front().node;
    const usize index = *kay::scene::findNode(original, node);
    const auto other = std::ranges::find_if(
        original.nodes, [&](const LevelNode& candidate)
        { return candidate.mesh.isValid() && candidate.mesh != original.nodes[index].mesh; });
    REQUIRE(other != original.nodes.end());
    Level changed = original;
    changed.nodes[index].mesh = other->mesh;
    REQUIRE(fixture.editor->document().change(changed, "Change the mesh"));
    fixture.frames(2);
    CHECK(fixture.lightmapOf(node) == 0);
    fixture.editor->document().undo();
    fixture.frames(2);
    CHECK(fixture.lightmapOf(node) == node);

    // Who plays sees them too.
    fixture.editor->startPlaying();
    fixture.frames(3);
    REQUIRE(fixture.editor->play() != nullptr);
    const kay::editor::PlaySession& play = *fixture.editor->play();
    CHECK(fixture.lightmapOf(play.scene(), play.entities()[index]) == node);
    fixture.editor->stopPlaying();

    fixture.editor->newLevel();
    fixture.frames(2);
    CHECK(fixture.editor->lightmaps().objectCount() == 0);
    CHECK(fixture.editor->lightmaps().light().lightmaps().isEmpty());
    CHECK(fixture.present.device->validationMessageCount() == 0);
}

TEST_CASE("editor::ModelLibrary: the models that kay-cook has made again are loaded again")
{
    BakeFixture fixture;
    const u32 before = fixture.editor->library().generation();
    REQUIRE(fixture.editor->openLevel(fixture.levelPath()));
    CHECK(fixture.editor->library().generation() == before); // the same files
    // More texels for each meter, which one writes in the file: the meshes are laid flat again.
    Level finer = fixture.editor->document().level();
    finer.lightmaps.texelsPerMeter *= 2.0f;
    const std::optional<std::string> text = kay::scene::levelToText(finer);
    REQUIRE(text.has_value());
    REQUIRE(kay::writeBinaryFile(fixture.levelPath(), std::as_bytes(std::span(*text))));
    fixture.cookAll();
    REQUIRE(fixture.editor->openLevel(fixture.levelPath()));
    CHECK(fixture.editor->library().generation() > before);
    fixture.frames(3);
    CHECK(fixture.present.device->validationMessageCount() == 0);
}

TEST_CASE("editor::LevelBake: the window Lightmaps saves the level, computes them and shows them")
{
    BakeFixture fixture;
    fixture.editor->preferences().bakeQuality = kay::editor::BakeQuality::Preview;
    Level changed = fixture.editor->document().level();
    changed.nodes[0].name = "Another name";
    REQUIRE(fixture.editor->document().change(changed, "Change the name"));
    CHECK(fixture.editor->bakeObstacle() == nullptr);
    fixture.push("###bake");
    REQUIRE(fixture.editor->bake().isRunning());
    CHECK_FALSE(fixture.editor->document().isModified());
    CHECK_FALSE(fixture.editor->startBake()); // one at a time
    fixture.push("###bake");                  // which now cancels
    CHECK((fixture.editor->bake().state() == State::Cancelled));

    // Somebody plays when they are ready: the game keeps what it has.
    REQUIRE(fixture.editor->startBake());
    fixture.editor->startPlaying();
    fixture.waitForBake();
    CHECK(fixture.editor->lightmaps().objectCount() == 0);
    fixture.editor->stopPlaying();
    fixture.frames(3);
    if (isDone(fixture.editor->bake()))
    {
        const kay::assets::Lightmaps lightmaps = cookedLightmaps(fixture);
        REQUIRE_FALSE(lightmaps.isEmpty());
        CHECK(fixture.editor->lightmaps().objectCount() == lightmaps.places.size());
        CHECK(fixture.lightmapOf(lightmaps.places.front().node) == lightmaps.places.front().node);
    }

    // Without a file in the content folder there is nothing to give to kay-cook.
    fixture.editor->newLevel();
    CHECK(fixture.editor->bakeObstacle() != nullptr);
    CHECK_FALSE(fixture.editor->startBake());
    fixture.frames(2);
    CHECK(fixture.present.device->validationMessageCount() == 0);
}
