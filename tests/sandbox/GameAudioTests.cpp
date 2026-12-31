// SPDX-License-Identifier: MIT
#include <string_view>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "GameAudio.h"
#include "GameLoop.h"
#include "SceneSounds.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "audio/AudioFixture.h"
#include "kay/core/CVar.h"
#include "kay/game/Body.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/Motion.h"
#include "kay/game/SoundEmitter.h"
#include "kay/io/FileSystem.h"
#include "kay/math/Math.h"
#include "kay/physics/CollisionShape.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/physics/Surface.h"
#include "kay/scene/Camera.h"
#include "kay/scene/Components.h"
#include "kay/scene/Scene.h"
#include "physics/PhysicsFixture.h"

using namespace kay;
using kay::math::Vec3;
using kay::sandbox::GameAudio;
using kay::tests::sineSound;
using kay::tests::wavFile;

namespace
{

// With the events that the sandbox plays, or with `events` in their place.
void writeSounds(io::FileSystem& files, const tests::ScratchDirectory& scratch, std::string_view events)
{
    REQUIRE(files.mount("content", scratch.path(), io::MountAccess::ReadWrite));
    REQUIRE(files.writeFileAtomic("content:/sounds/bell.wav", wavFile(sineSound(0.1))));
    REQUIRE(files.writeFileAtomic("content:/sounds/long.wav", wavFile(sineSound(20.0))));
    REQUIRE(files.writeTextAtomic("content:/sounds/sandbox.sounds.json", events));
}

constexpr std::string_view kEvents = R"({"version": 1, "events": {
    "Bell": {"sounds": ["bell.wav"]},
    "Fan": {"sounds": ["long.wav"], "distance": [1, 10]}
}})";

} // namespace

TEST_CASE("sandbox::GameAudio: plays an event at the start, with the volumes of the variables")
{
    const tests::ScratchDirectory scratch;
    io::FileSystem files;
    writeSounds(files, scratch, kEvents);

    GameAudio audio;
    CVarRegistry registry;
    audio.registerCVars(registry);
    CHECK(registry.execute("audio.volume.main 0.5").succeeded);
    REQUIRE(audio.start(files, nullptr, true, "Fan"));
    CHECK(audio.output().isSilent());
    CHECK(audio.mixer().statistics().sounds == 2);
    CHECK(audio.player().instanceCount() == 0);
    CHECK(audio.memoryBytes() > u64{20} * audio::kSampleRate * sizeof(i16));

    // Where the camera is, and only once.
    scene::World world;
    game::registerComponents(world);
    scene::Camera camera;
    camera.position = {100.0f, 0.0f, 0.0f};
    audio.update(world, camera, true);
    CHECK(audio.player().instanceCount() == 1);
    CHECK(audio.player().realCount() == 1);
    CHECK(audio.mixer().statistics().voices == 1);
    CHECK(audio.mixer().busVolume(audio::Bus::Main) == doctest::Approx(0.25f));
    audio.update(world, camera, true);
    CHECK(audio.player().instanceCount() == 1);
    // The camera goes away from it, and comes back.
    audio.update(world, {}, true);
    CHECK(audio.player().realCount() == 0);
    audio.update(world, camera, true);
    CHECK(audio.player().realCount() == 1);
    // Nothing is heard in the background, so nothing is mixed.
    audio.update(world, camera, false);
    CHECK(audio.mixer().busVolume(audio::Bus::Main) == 0.0f);
    CHECK(audio.player().realCount() == 0);
    CHECK(audio.player().instanceCount() == 1);
}

TEST_CASE("sandbox::GameAudio: does not start without its events")
{
    const tests::ExpectedErrors expected;
    {
        const tests::ScratchDirectory scratch;
        io::FileSystem files;
        REQUIRE(files.mount("content", scratch.path(), io::MountAccess::ReadWrite));
        GameAudio audio;
        CHECK_FALSE(audio.start(files, nullptr, true));
    }
    const tests::ScratchDirectory scratch;
    io::FileSystem files;
    writeSounds(files, scratch, kEvents);
    GameAudio audio;
    CHECK_FALSE(audio.start(files, nullptr, true, "Drum"));
}

TEST_CASE("sandbox::GameAudio: the section of the panel plays the events")
{
    const tests::ScratchDirectory scratch;
    io::FileSystem files;
    writeSounds(files, scratch, kEvents);
    GameAudio audio;
    CVarRegistry registry;
    audio.registerCVars(registry);
    REQUIRE(audio.start(files, nullptr, true));

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280.0f, 720.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // the fonts need no texture here
    scene::World world;
    game::registerComponents(world);
    const auto frame = [&](const Vec3& position)
    {
        scene::Camera camera;
        camera.position = position;
        audio.update(world, camera, true);
        ImGui::NewFrame();
        if (ImGui::Begin("Panel"))
        {
            ImGui::SetNextItemOpen(true);
            audio.drawPanelSection();
        }
        ImGui::End();
        ImGui::EndFrame();
    };
    // The button "Play" of an event.
    const auto play = [&](int event, const Vec3& position)
    {
        ImGui::ActivateItemByID(ImHashStr("Play", 0, ImGui::FindWindowByName("Panel")->GetID(event)));
        frame(position);
        frame(position);
    };
    const Vec3 here(3.0f, 0.0f, 0.0f);
    frame(here);
    frame(here);
    CHECK(audio.player().instanceCount() == 0);
    play(0, here);
    CHECK(audio.player().instanceCount() == 1);
    // Where the camera is.
    play(1, here);
    CHECK(audio.player().instanceCount() == 2);
    CHECK(audio.player().realCount() == 2);
    frame(Vec3(50.0f, 0.0f, 0.0f));
    frame(Vec3(50.0f, 0.0f, 0.0f));
    CHECK(audio.player().realCount() == 1);
    CHECK(audio.player().instanceCount() == 2);
    ImGui::DestroyContext();
}

TEST_CASE("sandbox::addSceneSounds: the objects that make a sound, in the middle of each")
{
    // Where the vent is heard says where it is: 0.1 less for each meter after the first.
    tests::EventsFixture sounds(R"("Ambience.Vent": {"sounds": ["long.wav"], "loops": true,
        "distance": [1, 11], "attenuation": "linear"})");
    scene::Scene scene;
    game::registerComponents(scene.world());
    const math::Aabb bounds{Vec3(4.0f, 0.0f, 0.0f), Vec3(6.0f, 0.0f, 0.0f)};
    for (const char* const name : {"wall_vents", "wall_vents", "wall_door", "tank"})
    {
        scene::EntityDesc desc;
        desc.name = name;
        const scene::Entity entity = scene.createEntity(desc);
        scene.world().add(entity, scene::MeshInstance(0, bounds));
    }
    // The tanks have no event here.
    CHECK(kay::sandbox::addSceneSounds(scene.world(), *sounds.player) == 2);
    game::updateSounds(scene.world(), *sounds.player, {});
    sounds.player->update();
    REQUIRE(sounds.playing("Ambience.Vent").size() == 2);
    CHECK(sounds.playing("Ambience.Vent").front().loudness == doctest::Approx(0.6f));
}

TEST_CASE("sandbox::GameAudio: what falls in the game is heard")
{
    const tests::ScratchDirectory scratch;
    io::FileSystem files;
    writeSounds(files, scratch,
                R"({"version": 1, "events": {"Hit.metal": {"sounds": ["long.wav"], "distance": [2, 25]}}})");
    GameAudio audio;
    REQUIRE(audio.start(files, nullptr, true));

    tests::PhysicsFixture physics;
    scene::Scene scene;
    game::TimeControl time;
    kay::sandbox::GameLoop game(scene, time, &physics.world);
    game.setSounds(&audio.contacts());
    physics.addFloor();
    scene::EntityDesc desc;
    desc.transform = glm::translate(math::Mat4(1.0f), Vec3(0.0f, 1.0f, -5.0f));
    physics::BodyDesc crate;
    crate.shape = physics::CollisionShape::box(Vec3(0.2f), Vec3(0.0f), physics::surfaceId("metal"));
    crate.motion = physics::BodyMotion::Dynamic;
    crate.layer = physics::CollisionLayer::Dynamic;
    crate.mass = 10.0f;
    REQUIRE(game::addBody(scene.world(), physics.world, scene.createEntity(desc), crate));

    const auto run = [&](u32 frames)
    {
        for (u32 i = 0; i < frames; ++i)
        {
            game.update(game::kStepNanoseconds);
            audio.update(scene.world(), scene::Camera{}, true);
        }
    };
    run(10); // 0.17 s: it is still falling
    CHECK(audio.player().instanceCount() == 0);
    run(50);
    CHECK(audio.player().instanceCount() >= 1);
    CHECK(audio.mixer().statistics().voices >= 1);
}
