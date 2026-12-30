// SPDX-License-Identifier: MIT
#include "kay/render/Console.h"

#include <algorithm>
#include <cfloat>
#include <span>
#include <utility>

#include <imgui.h>

#include "kay/core/CVar.h"
#include "kay/core/Log.h"

namespace kay::render
{
namespace
{

// The window at its first run: along the bottom of the image, from the right, clear of the debug panel.
constexpr f32 kWidth = 860.0f;
constexpr f32 kHeight = 320.0f;
constexpr f32 kMargin = 12.0f;
// The lines typed that Up can bring back.
constexpr usize kMaxHistory = 100;

[[nodiscard]] ImVec4 lineColor(LogLevel level)
{
    switch (level)
    {
        case LogLevel::Trace:
        case LogLevel::Debug:
            return ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
        case LogLevel::Warn:
            return {1.0f, 0.8f, 0.35f, 1.0f};
        case LogLevel::Error:
        case LogLevel::Fatal:
            return {1.0f, 0.45f, 0.4f, 1.0f};
        case LogLevel::Info:
        case LogLevel::Off:
            break;
    }
    return ImGui::GetStyleColorVec4(ImGuiCol_Text);
}

void replaceText(ImGuiInputTextCallbackData& data, int length, const std::string& text)
{
    data.DeleteChars(0, length);
    data.InsertChars(0, text.data(), text.data() + text.size());
}

} // namespace

Console::Console(CVarRegistry& registry, const LogHistory& log) : m_registry(&registry), m_log(&log)
{
    registry.addCommand({"clear", "Empties the console"}, "",
                        [this](std::span<const std::string>)
                        {
                            m_log->update(m_lines);
                            m_clearedNumber = m_lines.empty() ? 0 : m_lines.back().number;
                            return CVarReply{true, {}};
                        });
}

Console::~Console()
{
    m_registry->remove("clear");
}

void Console::setShown(bool shown)
{
    m_focusInput = shown;
    m_shown = shown;
}

void Console::submit(std::string_view line)
{
    constexpr std::string_view kBlanks = " \t";
    const usize first = line.find_first_not_of(kBlanks);
    if (first == std::string_view::npos)
    {
        return;
    }
    line = line.substr(first, line.find_last_not_of(kBlanks) - first + 1);
    if (m_history.empty() || m_history.back() != line)
    {
        if (m_history.size() == kMaxHistory)
        {
            m_history.erase(m_history.begin());
        }
        m_history.emplace_back(line);
    }
    m_historyPosition = m_history.size();
    m_scrollToEnd = true;

    logInfo("> {}", line);
    const CVarReply reply = m_registry->execute(line);
    // A message for each line, so that they all begin at the same column.
    std::string_view rest = reply.text;
    while (!rest.empty())
    {
        const usize end = std::min(rest.find('\n'), rest.size());
        logMessage(reply.succeeded ? LogLevel::Info : LogLevel::Warn, rest.substr(0, end));
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }
}

void Console::draw()
{
    if (!m_shown)
    {
        return;
    }
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x - kMargin, display.y - kMargin), ImGuiCond_FirstUseEver,
                            ImVec2(1.0f, 1.0f));
    ImGui::SetNextWindowSize(
        ImVec2(std::min(kWidth, display.x - 2.0f * kMargin), std::min(kHeight, 0.5f * display.y)),
        ImGuiCond_FirstUseEver);
    if (m_focusInput)
    {
        ImGui::SetNextWindowCollapsed(false);
    }
    if (ImGui::Begin(kWindowName, &m_shown))
    {
        drawLines();
        drawInput();
    }
    ImGui::End();
}

void Console::drawLines()
{
    m_log->update(m_lines);
    const auto first = std::ranges::upper_bound(m_lines, m_clearedNumber, {}, &LogHistory::Line::number);
    const std::span<const LogHistory::Line> lines(first, m_lines.end());

    // The candidates of Tab stay until the line changes.
    if (m_completedLine != m_input.data())
    {
        m_candidates.clear();
    }
    f32 footerHeight = ImGui::GetFrameHeightWithSpacing();
    if (!m_candidates.empty())
    {
        footerHeight +=
            ImGui::CalcTextSize(m_candidates.c_str(), nullptr, false, ImGui::GetContentRegionAvail().x).y +
            ImGui::GetStyle().ItemSpacing.y;
    }
    if (ImGui::BeginChild("##lines", ImVec2(0.0f, -footerHeight), ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_HorizontalScrollbar))
    {
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(lines.size()), ImGui::GetTextLineHeightWithSpacing());
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                const LogHistory::Line& line = lines[static_cast<usize>(i)];
                ImGui::PushStyleColor(ImGuiCol_Text, lineColor(line.level));
                ImGui::TextUnformatted(line.text.data(), line.text.data() + line.text.size());
                ImGui::PopStyleColor();
            }
        }
        // It follows the log while it is scrolled to its end.
        if (m_scrollToEnd || ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
        {
            ImGui::SetScrollHereY(1.0f);
        }
        m_scrollToEnd = false;
    }
    ImGui::EndChild();
    if (!m_candidates.empty())
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", m_candidates.c_str());
        ImGui::PopTextWrapPos();
    }
}

void Console::drawInput()
{
    if (m_focusInput)
    {
        ImGui::SetKeyboardFocusHere();
        m_focusInput = false;
    }
    constexpr ImGuiInputTextFlags kFlags =
        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_EscapeClearsAll |
        ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_CallbackHistory;
    const bool wasEmpty = m_input.front() == '\0';
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputTextWithHint("##input", "help, list or the name of a variable; Tab completes it",
                                 m_input.data(), m_input.size(), kFlags, &Console::onKey, this))
    {
        const std::string line = m_input.data();
        m_input.front() = '\0';
        submit(line);
        ImGui::SetKeyboardFocusHere(-1); // Enter takes the keyboard away from it
    }
    else if (wasEmpty && ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        m_shown = false;
    }
}

int Console::onKey(ImGuiInputTextCallbackData* data)
{
    Console& console = *static_cast<Console*>(data->UserData);
    if (data->EventFlag == ImGuiInputTextFlags_CallbackCompletion)
    {
        console.complete(*data);
    }
    else if (data->EventFlag == ImGuiInputTextFlags_CallbackHistory)
    {
        console.recall(*data, data->EventKey == ImGuiKey_UpArrow);
    }
    return 0;
}

void Console::complete(ImGuiInputTextCallbackData& data)
{
    // Up to the cursor: what follows it stays.
    const std::string_view typed(data.Buf, static_cast<usize>(data.CursorPos));
    const CVarCompletion completion = m_registry->complete(typed);
    if (completion.line != typed)
    {
        replaceText(data, data.CursorPos, completion.line);
        data.CursorPos = static_cast<int>(completion.line.size());
    }
    m_candidates.clear();
    if (completion.candidates.size() > 1)
    {
        for (const std::string& candidate : completion.candidates)
        {
            m_candidates += m_candidates.empty() ? "" : "  ";
            m_candidates += candidate;
        }
    }
    m_completedLine.assign(data.Buf, static_cast<usize>(data.BufTextLen));
}

void Console::recall(ImGuiInputTextCallbackData& data, bool older)
{
    const usize newest = m_history.size();
    if (older ? m_historyPosition == 0 : m_historyPosition == newest)
    {
        return;
    }
    if (m_historyPosition == newest)
    {
        m_draft.assign(data.Buf, static_cast<usize>(data.BufTextLen));
    }
    m_historyPosition = older ? m_historyPosition - 1 : m_historyPosition + 1;
    replaceText(data, data.BufTextLen, m_historyPosition == newest ? m_draft : m_history[m_historyPosition]);
}

} // namespace kay::render
