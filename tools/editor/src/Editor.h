// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "EditorDocument.h"
#include "EditorPreferences.h"
#include "LevelScene.h"
#include "ModelLibrary.h"
#include "OutlinerPanel.h"
#include "Selection.h"
#include "ViewportPanel.h"
#include "ViewportTools.h"
#include "kay/core/CVar.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/game/ActionMap.h"
#include "kay/game/BindingsFile.h"
#include "kay/game/FlyCamera.h"
#include "kay/game/InputSettings.h"
#include "kay/platform/FileDialog.h"
#include "kay/platform/Input.h"
#include "kay/platform/Window.h"
#include "kay/render/Console.h"
#include "kay/render/DebugDraw.h"
#include "kay/render/DebugPanel.h"
#include "kay/render/ImGuiRenderer.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/Renderer.h"

namespace kay
{
class JobSystem;
class LogHistory;
} // namespace kay

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::rhi
{
class Device;
} // namespace kay::rhi

namespace kay::editor
{

// Everything that it points to must outlive the editor.
struct EditorDesc
{
    rhi::Device* device = nullptr;
    // nullptr for a test without one: then there is no dialog, and no title.
    platform::Window* window = nullptr;
    // With the content that is edited, and the cooked files in it, as "content:/"; the files of the editor
    // itself as "editor:/"; and, with `remember`, a folder to write in as "user:/".
    const io::FileSystem* files = nullptr;
    JobSystem* jobs = nullptr;
    const LogHistory* log = nullptr;
    std::filesystem::path shaderFolder; // bin/shaders/ next to the program
    std::filesystem::path levelFolder;  // where the dialogs start
    std::filesystem::path layoutPath;   // where ImGui keeps the places of the windows; empty: nowhere
    // Reads what was left by the runs before, and writes for those after.
    bool remember = false;
};

// The editor: the level that is open, its 3D view and the windows around it. The program has the window, the
// device and the loop:
//
//     platform->pumpEvents(*window, input);
//     editor->update(input, frameNanoseconds);
//     const bool drawing = device->beginFrame(window->pixelSize());
//     if (drawing)
//     {
//         graph.clear();
//         ... editor->addPasses(graph, backbuffer, input, {window->size(), window->pixelSize()}) ...
//         ... execute the graph, device->endFrame()
//     }
//     editor->endFrame(drawing ? &graph : nullptr);
class Editor
{
public:
    // nullptr, after logging why, when a shader or a file of the editor is missing.
    [[nodiscard]] static std::unique_ptr<Editor> create(const EditorDesc& desc);
    ~Editor();
    Editor(const Editor&) = delete;
    Editor& operator=(const Editor&) = delete;
    Editor(Editor&&) = delete;
    Editor& operator=(Editor&&) = delete;

    // What the menu File does. Not between Device::beginFrame and endFrame. False, after logging why, when a
    // file cannot be read or written: nothing else changes.
    void newLevel();
    bool openLevel(const std::filesystem::path& file);
    // The level that was open at the end of the run before. False when there is none, or it cannot be read.
    bool openLastLevel();
    bool saveLevel();
    bool saveLevelAs(const std::filesystem::path& file);

    // Once per iteration, before Device::beginFrame, `frameNanoseconds` after the last call: does what the
    // menu and the dialogs have asked for, and moves the camera.
    void update(const platform::Input& input, u64 frameNanoseconds);
    // The windows and the 3D view in one of them, into `target`, all of which they cover. `frame` has the
    // sizes of the window; the rest of it is up to the editor. False, after logging why, when the graph must
    // not be executed.
    [[nodiscard]] bool addPasses(render::RenderGraph& graph, render::GraphTexture target,
                                 const platform::Input& input, render::ImGuiFrameDesc frame);
    // At the end of each iteration; `drawnGraph` is nullptr when no frame was drawn.
    void endFrame(const render::RenderGraph* drawnGraph);

    [[nodiscard]] const EditorDocument& document() const { return m_document; }
    [[nodiscard]] LevelScene& levelScene() { return m_levelScene; }
    [[nodiscard]] Selection& selection() { return m_selection; }
    [[nodiscard]] const ModelLibrary& library() const { return m_library; }
    [[nodiscard]] const ViewportPanel& viewport() const { return m_viewport; }
    [[nodiscard]] const ViewportTools& tools() const { return m_tools; }
    [[nodiscard]] render::RenderSettings& settings() { return m_settings; }
    [[nodiscard]] CVarRegistry& variables() { return m_variables; }
    // Whether the user wants to leave, from the menu.
    [[nodiscard]] bool wantsToQuit() const { return m_quit; }
    // "room - KayEngine Editor"
    [[nodiscard]] std::string title() const;

private:
    enum class Request : u8
    {
        New,
        Open,
        Save,
        SaveAs,
        Quit,
    };

    explicit Editor(const EditorDesc& desc);
    [[nodiscard]] bool load();
    // Another level has come: its models, its settings, and the camera.
    void showLevel();
    // Gives the variables that the level has changed the values of before, and those of the level that is
    // open to the ones it names.
    void applyLevelSettings();
    void rememberLevel();
    // Writes the preferences when they have changed since the last time.
    void rememberPreferences();

    void carryOut(Request request);
    void showDialog(platform::FileDialogKind kind);
    void takeDialogResult();
    void moveCamera(const platform::Input& input, u64 frameNanoseconds);

    void drawInterface();
    void drawMenu();
    void drawDockspace();
    void drawInspector();
    void drawStatistics();
    [[nodiscard]] bool addView(render::RenderGraph& graph, render::GraphTexture image);

    EditorDesc m_desc;
    EditorPreferences m_preferences;
    EditorPreferences m_savedPreferences; // as they are in the file
    render::RenderSettings m_settings;
    CVarRegistry m_variables;
    std::vector<std::string> m_levelVariables; // those that the level has changed

    EditorDocument m_document;
    ModelLibrary m_library;
    LevelScene m_levelScene;
    Selection m_selection;

    game::InputSettings m_inputSettings;
    game::ActionMap m_actions;
    game::FlyCameraActions m_cameraActions;
    game::BindingsFile m_bindings;
    game::FlyCamera m_flyCamera;
    bool m_mouseHeld = false; // by the view, which it turns: the pointer is hidden

    std::optional<render::Renderer> m_renderer; // after load, never empty
    std::optional<render::ImGuiRenderer> m_imgui;
    render::DebugPanel m_statistics;
    render::Console m_console;
    ViewportPanel m_viewport;
    ViewportTools m_tools;
    render::DebugDraw m_debugDraw; // over the 3D view
    OutlinerPanel m_outliner;
    bool m_resetLayout = false;
    // The frames until the 3D view gets the keyboard, which at the start the line of the console takes.
    u32 m_focusView = 3;

    render::RenderView m_view;
    std::optional<math::Mat4> m_previousClipFromWorld; // of the last frame with a view
    bool m_cameraCut = true;
    Stopwatch m_viewStopwatch;      // since the last frame with a view
    Stopwatch m_interfaceStopwatch; // since the last frame

    std::vector<Request> m_requests; // of the menu, for the next update
    platform::FileDialog m_dialog;
    platform::FileDialogKind m_dialogKind = platform::FileDialogKind::Open;
    std::string m_shownTitle;
    bool m_quit = false;
};

} // namespace kay::editor
