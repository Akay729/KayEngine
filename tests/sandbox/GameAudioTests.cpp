// SPDX-License-Identifier: MIT
#include <doctest/doctest.h>

#include "GameAudio.h"
#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "audio/AudioFixture.h"
#include "kay/core/CVar.h"
#include "kay/io/FileSystem.h"

using namespace kay;
using kay::sandbox::GameAudio;
using kay::tests::sineSound;
using kay::tests::wavFile;

TEST_CASE("sandbox::GameAudio: plays a sound at the start, with the volumes of the variables")
{
    const tests::ScratchDirectory scratch;
    io::FileSystem files;
    REQUIRE(files.mount("content", scratch.path(), io::MountAccess::ReadWrite));
    REQUIRE(files.writeFileAtomic("content:/sounds/bell.wav", wavFile(sineSound(0.1))));
    REQUIRE(files.writeFileAtomic("content:/sounds/long.wav", wavFile(sineSound(20.0))));

    GameAudio audio;
    CVarRegistry registry;
    audio.registerCVars(registry);
    CHECK(registry.execute("audio.volume.main 0.5").succeeded);
    REQUIRE(audio.start(files, true, "long.wav"));
    CHECK(audio.output().isSilent());
    CHECK(audio.mixer().statistics().sounds == 2);
    CHECK(audio.mixer().statistics().voices == 0);
    CHECK(audio.memoryBytes() > u64{20} * audio::kSampleRate * sizeof(i16));

    audio.update(true);
    CHECK(audio.mixer().statistics().voices == 1);
    CHECK(audio.mixer().busVolume(audio::Bus::Main) == doctest::Approx(0.25f));
    // Once, and silent in the background.
    audio.update(false);
    CHECK(audio.mixer().statistics().voices == 1);
    CHECK(audio.mixer().busVolume(audio::Bus::Main) == 0.0f);
}

TEST_CASE("sandbox::GameAudio: does not start without its sounds")
{
    const tests::ExpectedErrors expected;
    const tests::ScratchDirectory scratch;
    io::FileSystem files;
    REQUIRE(files.mount("content", scratch.path(), io::MountAccess::ReadWrite));
    GameAudio withoutTheBell;
    CHECK_FALSE(withoutTheBell.start(files, true));

    REQUIRE(files.writeFileAtomic("content:/sounds/bell.wav", wavFile(sineSound(0.1))));
    GameAudio withoutTheFirst;
    CHECK_FALSE(withoutTheFirst.start(files, true, "missing.wav"));
}
