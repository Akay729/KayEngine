// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "EditorDocument.h"
#include "EditorPreferences.h"
#include "InspectorPanel.h"
#include "LevelBake.h"
#include "LevelScene.h"
#include "LightmapLibrary.h"
#include "MeshPicker.h"
#include "ModelLibrary.h"
#include "OutlinerPanel.h"
#include "PlaySession.h"
#include "Selection.h"
#include "ViewportPanel.h"
#include "ViewportTools.h"
#include "kay/core/CVar.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/game/ActionMap.h"
#include "kay/game/BindingsFile.h"
#include "kay/game/Character.h"
#include "kay/game/CharacterSettings.h"
#include "kay/game/FixedStepClock.h"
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
#include "kay/scene/VisibleCells.h"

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

// Everything that it points to must outlive the editor, and so must a physics::PhysicsLibrary, which it needs
// to play the level.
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
    // For the lightmaps: the folder is the one of "content:/". Without the programs they are shown, and not
    // computed.
    BakeTools bakeTools;
    std::filesystem::path layoutPath; // where ImGui keeps the places of the windows; empty: nowhere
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

    // What the menu Play does. A copy of the level becomes a game in the 3D view, which has the mouse and the
    // keys until Escape, and has them back with a click. What one changes of the level meanwhile is for the
    // next time. Not between Device::beginFrame and endFrame. Starting again starts from the beginning.
    void startPlaying();
    // The editor is as it was: its camera too. Another level that is opened stops the game first.
    void stopPlaying();
    // nullptr while nobody plays.
    [[nodiscard]] PlaySession* play() { return m_play ? &*m_play : nullptr; }
    [[nodiscard]] const PlaySession* play() const { return m_play ? &*m_play : nullptr; }
    // Whether the mouse and the keys are of who plays, or of the camera.
    [[nodiscard]] bool holdsMouse() const { return m_mouseHeld; }

    // What the button of the window "Lightmaps" does: saves the level and computes its lightmaps while the
    // editor goes on, with the quality of the preferences; once they are ready they are in the 3D view, or,
    // while somebody plays, when they stop. False when they cannot be computed: bakeObstacle says why, or the
    // log, when the level cannot be saved.
    bool startBake();
    // Nothing when there is none: the lightmaps that the level had stay.
    void cancelBake() { m_bake.cancel(); }
    [[nodiscard]] const LevelBake& bake() const { return m_bake; }
    // Why the lightmaps of the level that is open cannot be computed; nullptr when they can.
    [[nodiscard]] const char* bakeObstacle() const;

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

    // What the user does by hand in the windows, for whoever does it in another way.
    [[nodiscard]] EditorDocument& document() { return m_document; }
    [[nodiscard]] LevelScene& levelScene() { return m_levelScene; }
    [[nodiscard]] Selection& selection() { return m_selection; }
    [[nodiscard]] const ModelLibrary& library() const { return m_library; }
    [[nodiscard]] const LightmapLibrary& lightmaps() const { return m_lightmaps; }
    [[nodiscard]] const ViewportPanel& viewport() const { return m_viewport; }
    [[nodiscard]] const ViewportTools& tools() const { return m_tools; }
    [[nodiscard]] render::RenderSettings& settings() { return m_settings; }
    [[nodiscard]] EditorPreferences& preferences() { return m_preferences; }
    [[nodiscard]] CVarRegistry& variables() { return m_variables; }
    // Whether the user wants to leave, and has answered about what is not saved.
    [[nodiscard]] bool wantsToQuit() const { return m_quit; }
    // "room - KayEngine Editor", with a star after the name when there is something to save.
    [[nodiscard]] std::string title() const;

private:
    enum class Request : u8
    {
        New,
        Open,
        Save,
        SaveAs,
        Quit,
        Undo,
        Redo,
        Duplicate,
        Delete,
        Play, // or stop
        Pause,
        OneStep,
        Bake,
    };
    // What the menu Add makes.
    enum class NewNode : u8
    {
        Empty,
        PointLight,
        SpotLight,
        DirectionalLight,
        ReflectionProbe,
        Start,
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
    // New, Open and Quit, after which the level that is open is no more.
    void leaveLevel(Request request);
    // What was waiting for the level to be saved goes on.
    void continueAfterSave(bool saved);
    void duplicateSelection();
    void deleteSelection();
    void addNewNode(NewNode what);
    void addMesh(const CatalogMesh& mesh);
    // In front of the camera, where one sees it.
    void addInFront(scene::Level next, scene::LevelNode node, std::string name);
    // Where it is.
    void addSelected(scene::Level next, scene::LevelNode node, std::string name);
    // Loads the models of the level that are not here yet, and all of them again when kay-cook has made one
    // since; the other, only when the level has others than the last time.
    void loadModels();
    void loadNewModels();
    // The level has another file, or none.
    void findContentPath();
    // Goes on with the lightmaps, and shows them when they are ready.
    void updateBake();
    void showDialog(platform::FileDialogKind kind);
    void takeDialogResult();
    // The actions, and what they move: the camera, or the game.
    void handleInput(const platform::Input& input, u64 frameNanoseconds);

    void drawInterface();
    void drawMenu();
    void drawDockspace();
    void drawAddMenu();
    void drawPlayMenu();
    // Play, Pause and Stop, in the middle of the menu bar.
    void drawPlayButtons();
    // In the 3D view, what the keys do there while somebody plays.
    void drawPlayHint();
    // The tools of the 3D view, and what the gizmo does to the level.
    void drawTools();
    void drawQuestion();
    void drawStatistics();
    void drawBake();
    [[nodiscard]] bool addView(render::RenderGraph& graph, render::GraphTexture image);
    // What the 3D view shows: the level, or the game.
    [[nodiscard]] scene::Scene& shownScene() { return m_play ? m_play->scene() : m_levelScene.scene(); }

    EditorDesc m_desc;
    EditorPreferences m_preferences;
    EditorPreferences m_savedPreferences; // as they are in the file
    render::RenderSettings m_settings;
    CVarRegistry m_variables;
    std::vector<std::string> m_levelVariables; // those that the level has changed

    EditorDocument m_document;
    ModelLibrary m_library;
    // Of the level inside the content folder, as "levels/room.level.json": empty when it has no file there.
    std::string m_contentPath;
    LightmapLibrary m_lightmaps; // of the level
    LevelBake m_bake;
    bool m_hasNewLightmaps = false;                // ready, and not here yet
    std::vector<scene::LevelModel> m_loadedModels; // those of the level when the library loaded them
    LevelScene m_levelScene;
    Selection m_selection;

    game::InputSettings m_inputSettings;
    game::ActionMap m_actions;
    game::FlyCameraActions m_cameraActions;
    game::CharacterActions m_playerActions; // off while nobody walks
    game::BindingsFile m_bindings;
    game::FlyCamera m_flyCamera;
    bool m_mouseHeld = false; // by the view, which it turns: the pointer is hidden

    game::CharacterSettings m_characterSettings;
    game::TimeControl m_time;
    std::optional<PlaySession> m_play;  // while somebody plays
    bool m_playerHasInput = false;      // the mouse and the keys are of who walks, until Escape
    scene::VisibleCells m_visibleCells; // from the camera of the game

    std::optional<render::Renderer> m_renderer; // after load, never empty
    std::optional<render::ImGuiRenderer> m_imgui;
    render::DebugPanel m_statistics;
    render::Console m_console;
    ViewportPanel m_viewport;
    ViewportTools m_tools;
    render::DebugDraw m_debugDraw; // over the 3D view
    OutlinerPanel m_outliner;
    InspectorPanel m_inspector;
    MeshPicker m_meshPicker;
    bool m_resetLayout = false;
    // The frames until the 3D view gets the keyboard, which at the start the line of the console takes.
    u32 m_focusView = 3;

    render::RenderView m_view;
    std::optional<math::Mat4> m_previousClipFromWorld; // of the last frame with a view
    bool m_cameraCut = true;
    Stopwatch m_viewStopwatch;      // since the last frame with a view
    Stopwatch m_interfaceStopwatch; // since the last frame

    std::vector<Request> m_requests; // of the menu, for the next update
    // One that would lose what is not saved: first while the user is asked, then while the level is saved.
    std::optional<Request> m_asked;
    std::optional<Request> m_discarded; // the same, when the user does not want to save
    std::optional<Request> m_afterSave;
    platform::FileDialog m_dialog;
    platform::FileDialogKind m_dialogKind = platform::FileDialogKind::Open;
    std::string m_shownTitle;
    bool m_quit = false;
};

} // namespace kay::editor
