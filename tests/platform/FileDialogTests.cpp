// SPDX-License-Identifier: MIT
// Both cases need an environment of their own: each has its entry in tests/CMakeLists.txt.
#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>

#include <doctest/doctest.h>

#include "ScopedLogLevel.h"
#include "ScratchDirectory.h"
#include "kay/core/Time.h"
#include "kay/platform/FileDialog.h"
#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"
#include "kay/platform/Window.h"

namespace
{

using kay::platform::FileDialog;
using kay::platform::FileDialogDesc;
using kay::platform::FileDialogKind;
using kay::platform::FileDialogResult;
using kay::platform::Platform;
using kay::platform::Window;

struct DialogFixture
{
    std::optional<Platform> platform;
    std::optional<Window> window;
    kay::platform::Input input;

    DialogFixture()
    {
        kay::platform::PlatformDesc desc;
        desc.appName = "kay-tests";
        desc.videoDriver = "offscreen";
        platform = Platform::create(desc);
        REQUIRE(platform.has_value());
        window = Window::create(*platform, {});
        REQUIRE(window.has_value());
    }

    // What comes of the dialog, as a loop of frames would wait for it.
    [[nodiscard]] FileDialogResult ask(FileDialogKind kind, const std::filesystem::path& location)
    {
        FileDialog dialog;
        CHECK_FALSE(dialog.isOpen());
        CHECK_FALSE(dialog.takeResult().has_value());
        FileDialogDesc desc;
        desc.kind = kind;
        desc.filterName = "Levels";
        desc.filterExtension = "level.json";
        desc.location = location;
        dialog.show(*window, desc);
        CHECK(dialog.isOpen());
        const kay::Stopwatch stopwatch;
        std::optional<FileDialogResult> result = dialog.takeResult();
        while (!result && stopwatch.elapsedSeconds() < 20.0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            platform->pumpEvents(*window, input);
            result = dialog.takeResult();
        }
        REQUIRE(result.has_value());
        CHECK_FALSE(dialog.isOpen());
        return *result;
    }
};

} // namespace

TEST_CASE("platform::FileDialog: it gives the file that the user chooses" * doctest::skip())
{
    DialogFixture fixture;
    const kay::tests::ScratchDirectory scratch;
    const FileDialogResult opened = fixture.ask(FileDialogKind::Open, scratch.path());
    CHECK_FALSE(opened.failed);
    CHECK((opened.path == scratch.path() / u8"room \u00E8.level.json"));
    const FileDialogResult saved = fixture.ask(FileDialogKind::Save, scratch.path());
    CHECK_FALSE(saved.failed);
    CHECK((saved.path == scratch.path() / "saved.level.json"));

    const FileDialogResult cancelled = fixture.ask(FileDialogKind::Open, scratch.path() / "cancel");
    CHECK_FALSE(cancelled.failed);
    CHECK(cancelled.path.empty());
}

TEST_CASE("platform::FileDialog: without a dialog it fails" * doctest::skip())
{
    DialogFixture fixture;
    const kay::tests::ExpectedErrors expected;
    const FileDialogResult result = fixture.ask(FileDialogKind::Open, {});
    CHECK(result.failed);
    CHECK(result.path.empty());
}
