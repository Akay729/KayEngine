// SPDX-License-Identifier: MIT
// The console (kay::render::Console), in frames of ImGui that nothing displays, with the keys and the text
// that the keyboard would send. The lines it runs are tested in core/CVarTests.cpp.
#include <optional>
#include <string>
#include <string_view>

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include "ScopedLogLevel.h"
#include "kay/core/CVar.h"
#include "kay/core/Log.h"
#include "kay/core/LogHistory.h"
#include "kay/core/Types.h"
#include "kay/render/Console.h"

namespace
{

using kay::CVarFlags;
using kay::CVarRegistry;
using kay::f32;
using kay::LogHistory;
using kay::render::Console;

// Keeps the log of the console off stderr, at a level that shows it in every build.
class QuietLog : public kay::tests::ScopedLogLevel
{
public:
    QuietLog() : ScopedLogLevel(kay::LogLevel::Info) { kay::setStderrLogging(false); }
    ~QuietLog() { kay::setStderrLogging(true); } // the default: the logger has no getter for this flag
    QuietLog(const QuietLog&) = delete;
    QuietLog& operator=(const QuietLog&) = delete;
};

// ImGui without a renderer, and a console over three variables.
class ConsoleFixture
{
public:
    ConsoleFixture() : m_log(LogHistory::create(200))
    {
        REQUIRE(m_log.has_value());
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1280.0f, 720.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // the fonts need no texture here
        registry.addBool({"r.vsync", "Waits for the display", CVarFlags::None}, vsync);
        registry.addReal({"r.resolutionScale", "Size of the image", CVarFlags::None}, scale, 0.25f, 1.0f);
        registry.addReal({"r.resolutionLimit", "Its limit", CVarFlags::None}, limit, 0.0f, 1.0f);
        m_console.emplace(registry, *m_log);
        frame();
    }
    ~ConsoleFixture()
    {
        m_console.reset();
        ImGui::DestroyContext();
    }
    ConsoleFixture(const ConsoleFixture&) = delete;
    ConsoleFixture& operator=(const ConsoleFixture&) = delete;

    void frame()
    {
        ImGui::NewFrame();
        m_console->draw();
        ImGui::EndFrame();
    }

    // Opens the console and waits for its line to take the keyboard.
    void open()
    {
        console().setShown(true);
        // ImGui gives the keyboard to a widget some frames after it is asked to.
        for (int i = 0; i < 5; ++i)
        {
            frame();
        }
        REQUIRE(ImGui::GetIO().WantTextInput);
    }

    void type(const char* text)
    {
        ImGui::GetIO().AddInputCharactersUTF8(text);
        frame();
    }

    void press(ImGuiKey key)
    {
        ImGui::GetIO().AddKeyEvent(key, true);
        frame();
        ImGui::GetIO().AddKeyEvent(key, false);
        frame();
        frame();
    }

    void enter(const char* line)
    {
        type(line);
        press(ImGuiKey_Enter);
    }

    // What the window shows, through ImGui's log: the lines in view, the candidates and the line typed.
    [[nodiscard]] std::string text()
    {
        ImGui::NewFrame();
        ImGui::LogToBuffer();
        m_console->draw();
        std::string result = ImGui::GetCurrentContext()->LogBuffer.c_str();
        ImGui::LogFinish();
        ImGui::EndFrame();
        return result;
    }
    [[nodiscard]] bool shows(std::string_view part) { return text().find(part) != std::string::npos; }

    // The box of the lines, a child of the window.
    [[nodiscard]] static ImGuiWindow& lineBox()
    {
        for (ImGuiWindow* const window : ImGui::GetCurrentContext()->Windows)
        {
            if (std::string_view(window->Name).find("##lines") != std::string_view::npos)
            {
                return *window;
            }
        }
        FAIL("the console has no box of lines");
        return *ImGui::GetCurrentWindow();
    }

    [[nodiscard]] Console& console() { return *m_console; }

    CVarRegistry registry;
    bool vsync = true;
    f32 scale = 1.0f;
    f32 limit = 1.0f;

private:
    QuietLog m_quiet;
    std::optional<LogHistory> m_log;
    std::optional<Console> m_console;
};

} // namespace

TEST_CASE("render::Console: hidden it draws nothing, shown it takes the keyboard")
{
    ConsoleFixture fixture;
    CHECK_FALSE(fixture.console().isShown());
    CHECK(ImGui::FindWindowByName(Console::kWindowName) == nullptr);
    CHECK_FALSE(ImGui::GetIO().WantTextInput);
    fixture.open();
    CHECK(fixture.console().isShown());

    fixture.console().setShown(false);
    fixture.frame();
    fixture.frame();
    CHECK_FALSE(ImGui::GetIO().WantTextInput);
    // Open again, it takes the keyboard again.
    fixture.open();
}

TEST_CASE("render::Console: a line entered runs, and the log shows it with its answer")
{
    ConsoleFixture fixture;
    kay::logInfo("A line of the program");
    fixture.open();
    CHECK(fixture.shows("A line of the program"));
    CHECK(fixture.shows("Tab completes it")); // the hint of the empty line

    fixture.enter("r.vsync off");
    CHECK_FALSE(fixture.vsync);
    CHECK(fixture.shows("[info ] > r.vsync off"));
    CHECK(fixture.shows("[info ] r.vsync = off"));
    // The line is empty and has the keyboard: the next one can be typed.
    fixture.enter("  r.resolutionScale = 0.5  ");
    CHECK(fixture.scale == 0.5f);
    CHECK(fixture.shows("> r.resolutionScale = 0.5"));
    // An answer of several lines is as many messages, one under the other.
    fixture.enter("help r.vsync");
    CHECK(fixture.shows("[info ] r.vsync = off"));
    CHECK(fixture.shows("[info ]   Waits for the display"));
    // A mistake is a warning.
    fixture.enter("r.fsync on");
    CHECK(fixture.shows("[warn ] There is no variable or command named 'r.fsync'"));
    // An empty line does nothing.
    fixture.enter("   ");
    CHECK_FALSE(fixture.shows("> \n"));
    CHECK(fixture.console().isShown());
}

TEST_CASE("render::Console: Tab completes a word, or shows what it can become")
{
    ConsoleFixture fixture;
    fixture.open();
    fixture.type("r.v");
    fixture.press(ImGuiKey_Tab);
    fixture.type("of");
    fixture.press(ImGuiKey_Tab);
    fixture.press(ImGuiKey_Enter);
    CHECK_FALSE(fixture.vsync);
    CHECK(fixture.shows("> r.vsync off"));

    fixture.type("r.RES");
    fixture.press(ImGuiKey_Tab);
    CHECK(fixture.shows("r.resolutionLimit  r.resolutionScale"));
    // They go away when the line changes; the word was completed as far as they agree.
    fixture.type("S");
    fixture.frame();
    CHECK_FALSE(fixture.shows("r.resolutionLimit  r.resolutionScale"));
    fixture.press(ImGuiKey_Tab);
    fixture.enter("0.75");
    CHECK(fixture.scale == 0.75f);
}

TEST_CASE("render::Console: Up and Down go through the lines typed, and back to the one being typed")
{
    ConsoleFixture fixture;
    fixture.open();
    fixture.press(ImGuiKey_UpArrow); // nothing yet
    fixture.enter("r.resolutionScale 0.5");
    fixture.enter("r.resolutionScale 0.6");
    fixture.enter("r.resolutionScale 0.6"); // twice the same line counts once
    fixture.type("r.vsync off");
    fixture.press(ImGuiKey_UpArrow);
    CHECK(fixture.shows("r.resolutionScale 0.6"));
    fixture.press(ImGuiKey_UpArrow);
    fixture.press(ImGuiKey_UpArrow); // the first one stays
    fixture.press(ImGuiKey_Enter);
    CHECK(fixture.scale == 0.5f);
    CHECK(fixture.vsync);

    fixture.type("r.vsync off");
    fixture.press(ImGuiKey_UpArrow);
    fixture.press(ImGuiKey_DownArrow);
    fixture.press(ImGuiKey_DownArrow);
    fixture.press(ImGuiKey_Enter);
    CHECK(fixture.scale == 0.5f);
    CHECK_FALSE(fixture.vsync);
}

TEST_CASE("render::Console: Esc empties the line, then closes the console")
{
    ConsoleFixture fixture;
    fixture.open();
    fixture.type("r.vsync off");
    fixture.press(ImGuiKey_Escape);
    CHECK(fixture.console().isShown());
    CHECK(ImGui::GetIO().WantTextInput);
    fixture.press(ImGuiKey_Enter);
    CHECK(fixture.vsync);
    fixture.press(ImGuiKey_Escape);
    CHECK_FALSE(fixture.console().isShown());
}

TEST_CASE("render::Console: clear hides the lines so far, and leaves with the console")
{
    ConsoleFixture fixture;
    fixture.open();
    kay::logInfo("An old line");
    fixture.frame();
    CHECK(fixture.shows("An old line"));
    fixture.enter("clear");
    CHECK_FALSE(fixture.shows("An old line"));
    CHECK_FALSE(fixture.shows("> clear"));
    kay::logInfo("A new line");
    CHECK(fixture.shows("A new line"));

    const std::optional<LogHistory> log = LogHistory::create();
    REQUIRE(log.has_value());
    CVarRegistry registry;
    {
        Console console(registry, *log);
        CHECK(registry.execute("clear").succeeded);
    }
    CHECK_FALSE(registry.execute("clear").succeeded);
}

TEST_CASE("render::Console: it follows the log to its last line, unless one scrolls back")
{
    ConsoleFixture fixture;
    fixture.open();
    const auto logLines = [&fixture]
    {
        for (int i = 0; i < 50; ++i)
        {
            kay::logInfo("Message {}", i);
        }
        fixture.frame();
        fixture.frame();
    };
    logLines();
    const ImGuiWindow& box = ConsoleFixture::lineBox();
    const f32 firstEnd = box.ScrollMax.y;
    CHECK(firstEnd > 0.0f);
    CHECK(box.Scroll.y == firstEnd);
    logLines();
    CHECK(box.ScrollMax.y > firstEnd);
    CHECK(box.Scroll.y == box.ScrollMax.y);

    // Scrolled back it stays there, until a line is entered.
    ImGui::SetScrollY(&ConsoleFixture::lineBox(), 40.0f);
    fixture.frame();
    logLines();
    CHECK(box.Scroll.y == 40.0f);
    fixture.enter("r.vsync");
    CHECK(box.Scroll.y == box.ScrollMax.y);
}
