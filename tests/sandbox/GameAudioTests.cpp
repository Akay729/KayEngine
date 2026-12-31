// SPDX-License-Identifier: MIT
#include <string_view>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "GameAudio.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "audio/AudioFixture.h"
#include "kay/core/CVar.h"
#include "kay/io/FileSystem.h"
#include "kay/math/Math.h"
#include "kay/scene/Camera.h"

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
    scene::Camera camera;
    camera.position = {100.0f, 0.0f, 0.0f};
    audio.update(camera, true);
    CHECK(audio.player().instanceCount() == 1);
    CHECK(audio.player().realCount() == 1);
    CHECK(audio.mixer().statistics().voices == 1);
    CHECK(audio.mixer().busVolume(audio::Bus::Main) == doctest::Approx(0.25f));
    audio.update(camera, true);
    CHECK(audio.player().instanceCount() == 1);
    // The camera goes away from it, and comes back.
    audio.update({}, true);
    CHECK(audio.player().realCount() == 0);
    audio.update(camera, true);
    CHECK(audio.player().realCount() == 1);
    // Nothing is heard in the background, so nothing is mixed.
    audio.update(camera, false);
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
    const auto frame = [&](const Vec3& position)
    {
        scene::Camera camera;
        camera.position = position;
        audio.update(camera, true);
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
