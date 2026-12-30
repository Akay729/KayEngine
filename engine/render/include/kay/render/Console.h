// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/LogHistory.h"
#include "kay/core/Types.h"

struct ImGuiInputTextCallbackData;

namespace kay
{
class CVarRegistry;
}

namespace kay::render
{

// A console, an ImGui window: the last lines of the log above, and a line below to type the variables and the
// commands of a CVarRegistry into (CVarRegistry::execute). Tab completes the word, or shows what it can
// become; Up and Down go through the lines typed before; Esc empties the line, and closes the console when it
// is empty already. What is typed goes into the log too, with its answer, so the log file tells what was
// changed. It starts hidden:
//
//     if (input.wasKeyPressed(Key::F2))
//     {
//         console.setShown(!console.isShown());
//     }
//     // ...
//     imgui.beginFrame(input, frameInput);
//     console.draw();
//
// For the thread that uses the registry and ImGui. The registry and the history must outlive the console,
// which adds to the registry a command of its own, `clear`, and removes it at the end.
class Console
{
public:
    // Title of the window.
    static constexpr const char* kWindowName = "Console";

    Console(CVarRegistry& registry, const LogHistory& log);
    ~Console();
    // The registry holds its address.
    Console(const Console&) = delete;
    Console& operator=(const Console&) = delete;
    Console(Console&&) = delete;
    Console& operator=(Console&&) = delete;

    [[nodiscard]] bool isShown() const { return m_shown; }
    // Shows or hides the window. Shown, its line takes the keyboard.
    void setShown(bool shown);
    // Draws the window, when it is shown, after ImGuiRenderer::beginFrame and before addPass: a line entered
    // runs here.
    void draw();
    // Runs a line as if it had been typed.
    void submit(std::string_view line);

private:
    void drawLines();
    void drawInput();
    // ImGui calls it for Tab, Up and Down, with the console as user data.
    static int onKey(ImGuiInputTextCallbackData* data);
    void complete(ImGuiInputTextCallbackData& data);
    void recall(ImGuiInputTextCallbackData& data, bool older);

    CVarRegistry* m_registry = nullptr;
    const LogHistory* m_log = nullptr;
    std::vector<LogHistory::Line> m_lines; // those of m_log, as of the last draw
    u64 m_clearedNumber = 0;               // `clear` hides the lines up to this one
    bool m_shown = false;
    bool m_focusInput = false;  // the window has just been shown
    bool m_scrollToEnd = false; // a line has just been entered
    std::array<char, 512> m_input{};
    std::vector<std::string> m_history; // the lines typed, the last one at the end
    usize m_historyPosition = 0;        // the one shown; the size of m_history for the line being typed
    std::string m_draft;                // the line being typed, while an older one is shown
    std::string m_candidates;           // what the last Tab found, while the line stays as it left it
    std::string m_completedLine;
};

} // namespace kay::render
