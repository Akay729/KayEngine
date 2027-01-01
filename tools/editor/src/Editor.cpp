// SPDX-License-Identifier: MIT
#include "Editor.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <utility>

#include <imgui.h>
#include <imgui_internal.h> // the DockBuilder functions

#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/game/GameCVars.h"
#include "kay/game/SceneView.h"
#include "kay/io/FileSystem.h"
#include "kay/render/RenderCVars.h"
#include "kay/rhi/Device.h"

namespace kay::editor
{
namespace
{

constexpr std::string_view kCookedFolder = "content:/.cooked";
constexpr std::string_view kPreferencesPath = "user:/editor.json";
constexpr const char* kInspectorName = "Inspector";
constexpr const char* kLevelFilterName = "Levels";
constexpr const char* kLevelFilterExtension = "level.json";

// RenderSettings::emissiveScale for models whose materials emit a color, and not a luminance in cd/m²: the
// one that the sandbox gives to the same models.
constexpr f32 kColorEmissiveScale = 100.0f;
constexpr std::string_view kEmissiveScaleName = "r.emissiveScale";

// The color, linear, of what no window covers, for as long as the windows are being moved.
constexpr std::array<f32, 4> kBackdrop{0.01f, 0.01f, 0.012f, 1.0f};
// Of the 3D view where nothing is drawn, in cd/m²: a dark blue.
constexpr math::Vec3 kEmptySpace{2.6f, 2.6f, 4.1f};

} // namespace

std::unique_ptr<Editor> Editor::create(const EditorDesc& desc)
{
    KAY_ASSERT(desc.device != nullptr && desc.files != nullptr && desc.jobs != nullptr &&
               desc.log != nullptr);
    std::unique_ptr<Editor> editor(new Editor(desc));
    if (!editor->load())
    {
        return nullptr;
    }
    return editor;
}

Editor::Editor(const EditorDesc& desc)
    : m_desc(desc), m_library(*desc.device, *desc.files, *desc.jobs, std::string(kCookedFolder)),
      m_cameraActions(game::addFlyCameraActions(m_actions)),
      m_bindings(*desc.files, m_actions, {"editor:/input/editor.json", {}}),
      m_console(m_variables, *desc.log), m_viewport(*desc.device)
{
}

Editor::~Editor() = default;

bool Editor::load()
{
    render::Renderer::declarePasses(m_settings);
    m_settings.exposure.mode = render::ExposureMode::Automatic;
    m_settings.emissiveScale = kColorEmissiveScale;
    render::registerCVars(m_variables, m_settings);
    game::registerCVars(m_variables, m_inputSettings);
    if (!m_bindings.load())
    {
        return false; // already logged why
    }
    if (m_desc.remember)
    {
        m_preferences = loadPreferences(*m_desc.files, kPreferencesPath);
        m_savedPreferences = m_preferences;
    }

    render::RendererDesc rendererDesc;
    rendererDesc.shaderFolder = m_desc.shaderFolder;
    rendererDesc.outputFormat = m_desc.device->backbufferFormat();
    rendererDesc.picking = true;
    m_renderer = render::Renderer::create(*m_desc.device, rendererDesc);
    const std::filesystem::path shaderPath = m_desc.shaderFolder / "imgui.spv";
    const std::optional<std::vector<std::byte>> shader = readBinaryFile(shaderPath);
    if (!m_renderer || !shader)
    {
        return false; // already logged why
    }
    render::ImGuiRendererDesc imguiDesc;
    imguiDesc.shader = *shader;
    imguiDesc.shaderPath = shaderPath;
    imguiDesc.targetFormat = m_desc.device->backbufferFormat();
    imguiDesc.settingsPath = m_desc.layoutPath;
    m_imgui = render::ImGuiRenderer::create(*m_desc.device, imguiDesc);
    if (!m_imgui)
    {
        return false; // already logged why
    }
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigWindowsMoveFromTitleBarOnly = true; // dragging in the 3D view does not move its window
    m_console.setShown(true);
    newLevel();
    return true;
}

void Editor::newLevel()
{
    m_document.create();
    showLevel();
}

bool Editor::openLevel(const std::filesystem::path& file)
{
    if (!m_document.open(file))
    {
        return false; // already logged why
    }
    showLevel();
    rememberLevel();
    return true;
}

bool Editor::openLastLevel()
{
    const std::filesystem::path file(
        std::u8string(m_preferences.lastLevel.begin(), m_preferences.lastLevel.end()));
    std::error_code error;
    return !file.empty() && std::filesystem::is_regular_file(file, error) && openLevel(file);
}

bool Editor::saveLevel()
{
    return m_document.save();
}

bool Editor::saveLevelAs(const std::filesystem::path& file)
{
    if (!m_document.saveAs(file))
    {
        return false; // already logged why
    }
    rememberLevel();
    return true;
}

void Editor::rememberLevel()
{
    m_preferences.lastLevel = toUtf8String(m_document.file());
    rememberPreferences();
}

void Editor::rememberPreferences()
{
    if (m_desc.remember && m_preferences != m_savedPreferences)
    {
        m_savedPreferences = m_preferences;
        savePreferences(*m_desc.files, kPreferencesPath, m_preferences); // a failure is in the log
    }
}

void Editor::showLevel()
{
    const scene::Level& level = m_document.level();
    m_selection.clear();
    m_library.load(level, m_settings.textureMaxSize);
    m_levelScene.update(level, m_library);
    std::vector<scene::Entity> entities;
    entities.reserve(level.nodes.size());
    for (const scene::LevelNode& node : level.nodes)
    {
        entities.push_back(m_levelScene.entity(node.id));
    }
    placeCamera(m_levelScene.camera(), level, m_levelScene.scene(), entities, m_levelScene.bounds());
    m_cameraCut = true;
    applyLevelSettings();
}

void Editor::applyLevelSettings()
{
    for (const std::string& name : m_levelVariables)
    {
        if (const CVar* const variable = m_variables.find(name))
        {
            m_variables.setValue(name, variable->defaultValue());
        }
    }
    m_levelVariables.clear();

    const scene::Level& level = m_document.level();
    for (const scene::LevelSetting& setting : level.settings)
    {
        const CVar* const variable = m_variables.find(setting.name);
        if (variable != nullptr && variable->value() == variable->defaultValue())
        {
            m_levelVariables.push_back(setting.name);
        }
    }
    scene::applySettings(level, m_variables);
    if (m_library.givesLuminances() &&
        std::ranges::find(m_levelVariables, kEmissiveScaleName) == m_levelVariables.end())
    {
        m_settings.emissiveScale = 1.0f;
        m_levelVariables.emplace_back(kEmissiveScaleName);
    }
}

std::string Editor::title() const
{
    return std::format("{} - KayEngine Editor", m_document.name());
}

void Editor::update(const platform::Input& input, u64 frameNanoseconds)
{
    takeDialogResult();
    for (const Request request : std::exchange(m_requests, {}))
    {
        carryOut(request);
    }
    moveCamera(input, frameNanoseconds);

    f32 refreshRate = 0.0f;
    if (m_desc.window != nullptr)
    {
        refreshRate = m_desc.window->displayRefreshRate();
        if (std::string shown = title(); shown != m_shownTitle)
        {
            m_desc.window->setTitle(shown);
            m_shownTitle = std::move(shown);
        }
    }
    render::applyDeviceSettings(*m_desc.device, m_settings, refreshRate);
}

void Editor::carryOut(Request request)
{
    switch (request)
    {
        case Request::New:
            newLevel();
            break;
        case Request::Open:
            showDialog(platform::FileDialogKind::Open);
            break;
        case Request::Save:
            if (m_document.hasFile())
            {
                saveLevel();
                break;
            }
            [[fallthrough]];
        case Request::SaveAs:
            showDialog(platform::FileDialogKind::Save);
            break;
        case Request::Quit:
            m_quit = true;
            break;
    }
}

void Editor::showDialog(platform::FileDialogKind kind)
{
    if (m_desc.window == nullptr || m_dialog.isOpen())
    {
        return;
    }
    platform::FileDialogDesc desc;
    desc.kind = kind;
    desc.filterName = kLevelFilterName;
    desc.filterExtension = kLevelFilterExtension;
    desc.location = m_document.hasFile() ? m_document.file() : m_desc.levelFolder;
    m_dialogKind = kind;
    m_dialog.show(*m_desc.window, desc);
}

void Editor::takeDialogResult()
{
    const std::optional<platform::FileDialogResult> result = m_dialog.takeResult();
    if (!result || result->path.empty())
    {
        return;
    }
    if (m_dialogKind == platform::FileDialogKind::Open)
    {
        openLevel(result->path);
    }
    else
    {
        saveLevelAs(result->path);
    }
}

void Editor::moveCamera(const platform::Input& input, u64 frameNanoseconds)
{
    // The keys belong to the camera only while the mouse turns it: otherwise they are those of the windows.
    game::InputAccess access;
    access.keyboard = m_mouseHeld;
    access.mouse = m_mouseHeld || m_viewport.isHovered();
    m_actions.update(input, m_inputSettings, static_cast<f32>(static_cast<f64>(frameNanoseconds) * 1e-9),
                     access);
    if (m_actions.isMouseFollowed() != m_mouseHeld)
    {
        m_mouseHeld = !m_mouseHeld;
        if (m_desc.window != nullptr)
        {
            m_desc.window->setRelativeMouseMode(m_mouseHeld); // on failure the mouse still turns the camera
        }
    }
    m_flyCamera.update(m_levelScene.camera(), game::flyCameraInput(m_actions, m_cameraActions),
                       frameNanoseconds);
}

bool Editor::addPasses(render::RenderGraph& graph, render::GraphTexture target, const platform::Input& input,
                       render::ImGuiFrameDesc frame)
{
    {
        KAY_PROFILE_ZONE("Interface");
        frame.deltaSeconds = static_cast<f32>(m_interfaceStopwatch.elapsedSeconds());
        frame.mouseAvailable = !m_mouseHeld;
        m_interfaceStopwatch.reset();
        m_imgui->beginFrame(input, frame);
        Gizmo::beginFrame();
        drawInterface();
    }
    std::vector<render::GraphTexture> shown;
    if (m_viewport.isVisible())
    {
        const render::GraphTexture image =
            graph.importTexture(m_viewport.texture(), rhi::TextureState::ShaderRead, "Viewport");
        if (!addView(graph, image))
        {
            return false; // already logged why
        }
        shown.push_back(image);
    }
    graph.addPass("Backdrop").colorAttachment(target, rhi::LoadOp::Clear, kBackdrop);
    m_imgui->addPass(graph, target, shown);
    return true;
}

bool Editor::addView(render::RenderGraph& graph, render::GraphTexture image)
{
    const platform::Extent2D size = m_viewport.imageSize();
    const f32 aspect = static_cast<f32>(size.width) / static_cast<f32>(size.height);
    const scene::Level& level = m_document.level();
    m_levelScene.update(level, m_library);
    if (m_preferences.markers)
    {
        addMarkers(m_debugDraw, level, m_levelScene);
    }
    addSelection(m_debugDraw, level, m_levelScene, m_selection);
    // All the cells, also those that no portal shows: the camera goes through the walls.
    game::fillRenderView(m_levelScene.scene(), aspect, m_view);
    if (m_cameraCut)
    {
        m_previousClipFromWorld.reset();
    }
    m_view.cameraCut = m_cameraCut;
    m_cameraCut = false;
    m_view.camera.previousClipFromWorld = m_previousClipFromWorld;
    m_previousClipFromWorld = m_view.camera.projection * m_view.camera.view;
    m_view.background = kEmptySpace;
    m_view.deltaSeconds = static_cast<f32>(m_viewStopwatch.elapsedSeconds());
    m_viewStopwatch.reset();
    return m_renderer->addFrame(graph, {image, size}, m_view, m_library.assets(), m_settings, &m_debugDraw)
        .has_value();
}

void Editor::endFrame(const render::RenderGraph* drawnGraph)
{
    if (m_desc.window != nullptr)
    {
        m_desc.window->setTextInput(m_imgui->wantsTextInput());
    }
    if (m_statistics.update(*m_desc.device, drawnGraph))
    {
        m_statistics.setSystemMemory(std::array{
            render::SystemMemoryPart{"scene", m_levelScene.scene().systemMemoryBytes()},
            render::SystemMemoryPart{"render", m_renderer->systemMemoryBytes() +
                                                   m_library.assets().systemMemoryBytes()},
        });
    }
}

void Editor::drawInterface()
{
    drawMenu();
    drawDockspace();
    const scene::Level& level = m_document.level();
    m_selection.keepOnly(level);
    m_viewport.begin();
    const ViewportTools::View view{level, m_levelScene, m_viewport, *m_renderer, !m_mouseHeld};
    const std::vector<NodePose> poses = m_tools.draw(view, m_selection, m_preferences.gizmo);
    m_viewport.end();
    if (!poses.empty())
    {
        m_document.setPoses(poses);
    }
    m_outliner.draw(level, m_selection);
    drawInspector();
    drawStatistics();
    m_console.draw();
    if (m_focusView > 0 && --m_focusView == 0)
    {
        ImGui::SetWindowFocus(ViewportPanel::kWindowName);
    }
    if (!ImGui::IsAnyItemActive()) // not at each step of a value that is being dragged
    {
        rememberPreferences();
    }
}

void Editor::drawMenu()
{
    const auto item = [this](const char* label, const char* keys, ImGuiKeyChord chord, Request request)
    {
        // The keys work with the menu closed too, and not while the camera has the keyboard.
        const bool pressed =
            chord != ImGuiKey_None && !m_mouseHeld && ImGui::Shortcut(chord, ImGuiInputFlags_RouteGlobal);
        if (pressed)
        {
            m_requests.push_back(request);
        }
        return [this, label, keys, request]
        {
            if (ImGui::MenuItem(label, keys))
            {
                m_requests.push_back(request);
            }
        };
    };
    const auto newItem = item("New", "Ctrl+N", ImGuiMod_Ctrl | ImGuiKey_N, Request::New);
    const auto openItem = item("Open...", "Ctrl+O", ImGuiMod_Ctrl | ImGuiKey_O, Request::Open);
    const auto saveItem = item("Save", "Ctrl+S", ImGuiMod_Ctrl | ImGuiKey_S, Request::Save);
    const auto saveAsItem =
        item("Save as...", "Ctrl+Shift+S", ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S, Request::SaveAs);
    const auto quitItem = item("Quit", "Ctrl+Q", ImGuiMod_Ctrl | ImGuiKey_Q, Request::Quit);

    if (!ImGui::BeginMainMenuBar())
    {
        return;
    }
    if (ImGui::BeginMenu("File"))
    {
        newItem();
        openItem();
        saveItem();
        saveAsItem();
        ImGui::Separator();
        quitItem();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Window"))
    {
        if (ImGui::MenuItem("Console", nullptr, m_console.isShown()))
        {
            m_console.setShown(!m_console.isShown());
        }
        ImGui::MenuItem("Markers", nullptr, &m_preferences.markers);
        ImGui::SetItemTooltip("Show in the 3D view where the lights and the empty nodes are");
        ImGui::Separator();
        m_resetLayout |= ImGui::MenuItem("Default layout");
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

void Editor::drawDockspace()
{
    const ImGuiID dockspace = ImHashStr("KayEngine Editor");
    if (ImGui::DockBuilderGetNode(dockspace) == nullptr || m_resetLayout)
    {
        // The first run, or the user has lost their way: the tree on the left, the properties and the figures
        // on the right, the log below, the 3D view in the middle.
        m_resetLayout = false;
        ImGui::DockBuilderRemoveNode(dockspace);
        ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspace, ImGui::GetMainViewport()->WorkSize);
        ImGuiID middle = dockspace;
        const ImGuiID left = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Left, 0.18f, nullptr, &middle);
        const ImGuiID right = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Right, 0.27f, nullptr, &middle);
        const ImGuiID below = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Down, 0.25f, nullptr, &middle);
        ImGui::DockBuilderDockWindow(OutlinerPanel::kWindowName, left);
        ImGui::DockBuilderDockWindow(kInspectorName, right);
        ImGui::DockBuilderDockWindow(render::DebugPanel::kWindowName, right);
        ImGui::DockBuilderDockWindow(render::Console::kWindowName, below);
        ImGui::DockBuilderDockWindow(ViewportPanel::kWindowName, middle);
        ImGui::DockBuilderFinish(dockspace);
    }
    ImGui::DockSpaceOverViewport(dockspace);
}

void Editor::drawInspector()
{
    if (ImGui::Begin(kInspectorName))
    {
        const std::optional<usize> active = scene::findNode(m_document.level(), m_selection.active());
        if (active)
        {
            const scene::LevelNode& node = m_document.level().nodes[*active];
            ImGui::Text("%s", node.name.c_str());
            ImGui::TextDisabled("%s", kindOf(node));
        }
        else
        {
            ImGui::TextDisabled("Nothing is selected");
        }
    }
    ImGui::End();
}

void Editor::drawStatistics()
{
    m_statistics.draw(*m_desc.device, m_settings, m_renderer->exposure());
    if (ImGui::Begin(render::DebugPanel::kWindowName))
    {
        const scene::Level& level = m_document.level();
        ImGui::Text("Level %s: %zu nodes, %zu models, %zu cells", m_document.name().c_str(),
                    level.nodes.size(), level.models.size(), level.cells.size());
        const scene::Camera& camera = m_levelScene.camera();
        ImGui::Text("Camera %.2f,%.2f,%.2f,%.1f,%.1f", static_cast<f64>(camera.position.x),
                    static_cast<f64>(camera.position.y), static_cast<f64>(camera.position.z),
                    static_cast<f64>(math::degrees(camera.yaw)),
                    static_cast<f64>(math::degrees(camera.pitch)));
        // Of the previous frame.
        ImGui::Text("Parts %u, culled %u; triangles %llu", m_renderer->drawCount(), m_renderer->culledCount(),
                    static_cast<unsigned long long>(m_renderer->triangleCount()));
    }
    ImGui::End();
}

} // namespace kay::editor
