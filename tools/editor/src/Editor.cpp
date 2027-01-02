// SPDX-License-Identifier: MIT
#include "Editor.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <span>
#include <system_error>
#include <utility>

#include <imgui.h>
#include <imgui_internal.h> // the DockBuilder functions

#include "BakePanel.h"
#include "LevelEdits.h"
#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/game/GameCVars.h"
#include "kay/game/ProbeSpheres.h"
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
constexpr const char* kQuestionName = "Unsaved changes";
constexpr const char* kLevelFilterName = "Levels";
constexpr const char* kLevelFilterExtension = "level.json";

// RenderSettings::emissiveScale for models whose materials emit a color, and not a luminance in cd/m²: the
// one that the sandbox gives to the same models.
constexpr f32 kColorEmissiveScale = 100.0f;
constexpr std::string_view kEmissiveScaleName = "r.emissiveScale";

// The color, linear, of what no window covers, for as long as the windows are being moved.
constexpr std::array<f32, 4> kBackdrop{0.01f, 0.01f, 0.012f, 1.0f};
// Where something new is put, from the camera: near enough to be in the room.
constexpr f32 kNewNodeDistance = 2.0f; // meters
// Of the camera over the feet of who starts to play.
constexpr f32 kEyeHeight = 1.7f; // meters
// Of what is written over the 3D view, from its corner.
constexpr f32 kHintMargin = 8.0f;
// Of the 3D view where nothing is drawn, in cd/m²: a dark blue.
constexpr math::Vec3 kEmptySpace{2.6f, 2.6f, 4.1f};

// BakeOptions::samples.
[[nodiscard]] u32 samplesOf(BakeQuality quality)
{
    switch (quality)
    {
        case BakeQuality::Preview:
            return 16;
        case BakeQuality::Medium:
            return 256;
        case BakeQuality::Final:
            return 1024;
    }
    return 256;
}

// "Sofa", or "3 nodes": for the names of the steps.
[[nodiscard]] std::string describe(const scene::Level& level, std::span<const u32> nodes)
{
    const std::optional<usize> first =
        nodes.size() == 1 ? scene::findNode(level, nodes.front()) : std::nullopt;
    return first ? level.nodes[*first].name : std::format("{} nodes", nodes.size());
}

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
      m_lightmaps(*desc.device, *desc.files, std::string(kCookedFolder)),
      m_cameraActions(game::addFlyCameraActions(m_actions)),
      m_playerActions(game::addCharacterActions(m_actions)),
      m_bindings(*desc.files, m_actions, {"editor:/input/editor.json", {}}),
      m_console(m_variables, *desc.log), m_viewport(*desc.device),
      m_meshPicker(MeshCatalog(*desc.files, std::string(kCookedFolder)))
{
    m_actions.setEnabled(m_playerActions.context, false);
}

Editor::~Editor() = default;

bool Editor::load()
{
    render::Renderer::declarePasses(m_settings);
    m_settings.exposure.mode = render::ExposureMode::Automatic;
    m_settings.emissiveScale = kColorEmissiveScale;
    // Who builds a level looks at details: the image stays sharp, even when a frame takes longer.
    m_settings.dynamicResolution.enabled = false;
    render::registerCVars(m_variables, m_settings);
    game::registerCVars(m_variables, m_inputSettings);
    game::registerCVars(m_variables, m_characterSettings);
    game::registerCVars(m_variables, m_time);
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
    findContentPath();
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
    stopPlaying(); // what it draws may leave the library
    const scene::Level& level = m_document.level();
    m_selection.clear();
    loadModels(); // also those that kay-cook has made again: the lightmaps are for their latest layouts
    findContentPath();
    m_lightmaps.load(m_contentPath);
    m_levelScene.update(level, m_library, m_lightmaps);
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

void Editor::loadModels()
{
    m_library.load(m_document.level(), m_settings.textureMaxSize);
    m_loadedModels = m_document.level().models;
}

void Editor::loadNewModels()
{
    if (m_document.level().models != m_loadedModels)
    {
        loadModels();
    }
}

void Editor::findContentPath()
{
    m_contentPath.clear();
    if (!m_document.hasFile())
    {
        return;
    }
    std::error_code error;
    const std::filesystem::path folder =
        std::filesystem::weakly_canonical(m_desc.bakeTools.contentFolder, error);
    const std::filesystem::path file =
        error ? std::filesystem::path{} : std::filesystem::weakly_canonical(m_document.file(), error);
    const std::filesystem::path path = error ? std::filesystem::path{} : file.lexically_relative(folder);
    if (!path.empty() && *path.begin() != "..")
    {
        m_contentPath = toUtf8String(path);
    }
}

const char* Editor::bakeObstacle() const
{
    if (m_desc.bakeTools.cooker.empty() || m_desc.bakeTools.baker.empty())
    {
        return "This editor does not know where kay-cook and kay-bake are";
    }
    return m_contentPath.empty() ? "Save the level in the content folder first" : nullptr;
}

bool Editor::startBake()
{
    if (m_bake.isRunning() || bakeObstacle() != nullptr || (m_document.isModified() && !saveLevel()))
    {
        return false;
    }
    m_bake.start(m_desc.bakeTools, m_contentPath, samplesOf(m_preferences.bakeQuality));
    return m_bake.isRunning();
}

void Editor::updateBake()
{
    m_hasNewLightmaps |= m_bake.update();
    if (m_hasNewLightmaps && !m_play) // the game draws the models that may leave their place
    {
        m_hasNewLightmaps = false;
        loadModels();
        m_lightmaps.load(m_contentPath);
    }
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
    return std::format("{}{} - KayEngine Editor", m_document.name(), m_document.isModified() ? "*" : "");
}

void Editor::update(const platform::Input& input, u64 frameNanoseconds)
{
    takeDialogResult();
    if (m_desc.window != nullptr && m_desc.window->shouldClose())
    {
        m_desc.window->cancelClose(); // it is the editor that leaves, when there is nothing to lose
        m_requests.push_back(Request::Quit);
    }
    for (const Request request : std::exchange(m_requests, {}))
    {
        carryOut(request);
    }
    if (const std::optional<Request> request = std::exchange(m_discarded, std::nullopt))
    {
        leaveLevel(*request); // not in the middle of a frame, which draws the level
    }
    if (!m_play) // the models may take the place of those that the game draws
    {
        loadNewModels();
    }
    updateBake();
    handleInput(input, frameNanoseconds);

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
        case Request::Open:
        case Request::Quit:
            if (m_document.isModified())
            {
                m_asked = request; // drawQuestion
                break;
            }
            leaveLevel(request);
            break;
        case Request::Save:
            if (m_document.hasFile())
            {
                continueAfterSave(saveLevel());
                break;
            }
            [[fallthrough]];
        case Request::SaveAs:
            showDialog(platform::FileDialogKind::Save);
            break;
        case Request::Undo:
            m_document.undo();
            break;
        case Request::Redo:
            m_document.redo();
            break;
        case Request::Duplicate:
            duplicateSelection();
            break;
        case Request::Delete:
            deleteSelection();
            break;
        case Request::Play:
            m_play ? stopPlaying() : startPlaying();
            break;
        case Request::Pause:
            m_time.paused = !m_time.paused;
            break;
        case Request::OneStep:
            m_time.paused = true;
            ++m_time.singleSteps;
            break;
        case Request::Bake:
            startBake();
            break;
    }
}

void Editor::leaveLevel(Request request)
{
    if (request == Request::New)
    {
        newLevel();
    }
    else if (request == Request::Open)
    {
        showDialog(platform::FileDialogKind::Open);
    }
    else
    {
        m_quit = true;
    }
}

void Editor::continueAfterSave(bool saved)
{
    const std::optional<Request> next = std::exchange(m_afterSave, std::nullopt);
    if (next && saved)
    {
        leaveLevel(*next);
    }
}

void Editor::duplicateSelection()
{
    const std::vector<u32> roots = m_selection.roots(m_document.level());
    if (roots.empty())
    {
        return;
    }
    scene::Level next = m_document.level();
    std::vector<u32> copies = duplicateNodes(next, roots);
    if (m_document.change(next, "Duplicate " + describe(m_document.level(), roots)))
    {
        m_selection.set(std::move(copies));
    }
}

void Editor::deleteSelection()
{
    const std::vector<u32> roots = m_selection.roots(m_document.level());
    if (roots.empty())
    {
        return;
    }
    scene::Level next = m_document.level();
    removeNodes(next, roots);
    m_document.change(next, "Delete " + describe(m_document.level(), roots));
}

void Editor::addNewNode(NewNode what)
{
    scene::LevelNode node;
    switch (what)
    {
        case NewNode::Empty:
            node.name = "Empty";
            break;
        case NewNode::PointLight:
            node.name = "Point light";
            node.light = makeLight(assets::LightType::Point);
            break;
        case NewNode::SpotLight:
        case NewNode::DirectionalLight:
        {
            const bool isSpot = what == NewNode::SpotLight;
            node.name = isSpot ? "Spot light" : "Directional light";
            node.light = makeLight(isSpot ? assets::LightType::Spot : assets::LightType::Directional);
            // Down: a light shines along -Z.
            node.rotation = glm::angleAxis(math::radians(-90.0f), math::Vec3(1.0f, 0.0f, 0.0f));
            break;
        }
        case NewNode::ReflectionProbe:
            // Where the camera is: in the middle of what the picture has to show.
            node.name = "Reflection probe";
            node.reflection.emplace();
            node.position = m_levelScene.camera().position;
            addSelected(m_document.level(), std::move(node), "Add a reflection probe");
            return;
        case NewNode::Start:
        {
            // Where the camera is, looking where it looks.
            const scene::Camera& camera = m_levelScene.camera();
            node.name = "Start";
            node.start = true;
            node.position = camera.position - math::Vec3(0.0f, kEyeHeight, 0.0f);
            node.rotation = glm::angleAxis(camera.yaw, math::Vec3(0.0f, 1.0f, 0.0f));
            addSelected(m_document.level(), std::move(node), "Add a start");
            return;
        }
    }
    std::string name = "Add " + node.name;
    addInFront(m_document.level(), std::move(node), std::move(name));
}

void Editor::addMesh(const CatalogMesh& mesh)
{
    scene::Level next = m_document.level();
    addModel(next, mesh.model);
    scene::LevelNode node;
    node.name = mesh.name;
    node.mesh = mesh.guid;
    if (!mesh.bounds.isEmpty())
    {
        node.position = -mesh.bounds.center(); // which can be far from the origin of the mesh
    }
    addInFront(std::move(next), std::move(node), "Add " + mesh.name);
}

void Editor::addInFront(scene::Level next, scene::LevelNode node, std::string name)
{
    const scene::Camera& camera = m_levelScene.camera();
    const math::Vec3 forward = -math::Vec3(glm::inverse(camera.viewMatrix())[2]);
    node.position += camera.position + forward * kNewNodeDistance;
    addSelected(std::move(next), std::move(node), std::move(name));
}

void Editor::addSelected(scene::Level next, scene::LevelNode node, std::string name)
{
    const u32 id = addNode(next, std::move(node));
    if (m_document.change(next, std::move(name)))
    {
        m_selection.set(id);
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
    if (!result)
    {
        return;
    }
    if (m_dialogKind == platform::FileDialogKind::Save)
    {
        continueAfterSave(!result->path.empty() && saveLevelAs(result->path));
    }
    else if (!result->path.empty())
    {
        openLevel(result->path);
    }
}

void Editor::startPlaying()
{
    stopPlaying();
    loadNewModels();
    PlayDesc desc;
    desc.level = &m_document.level();
    desc.library = &m_library;
    desc.lightmaps = &m_lightmaps;
    desc.files = m_desc.files;
    desc.jobs = m_desc.jobs;
    desc.cookedFolder = kCookedFolder;
    desc.camera = m_levelScene.camera();
    desc.fromCamera = m_preferences.playFromCamera;
    m_play.emplace(desc);
    m_time.paused = false;
    m_playerHasInput = m_play->isWalking();
    m_actions.setEnabled(m_cameraActions.context, !m_play->isWalking());
    m_actions.setEnabled(m_playerActions.context, m_play->isWalking());
    m_focusView = 1; // away from a line that somebody was typing
    m_cameraCut = true;
}

void Editor::stopPlaying()
{
    if (!m_play)
    {
        return;
    }
    m_play.reset();
    m_playerHasInput = false;
    m_actions.setEnabled(m_cameraActions.context, true);
    m_actions.setEnabled(m_playerActions.context, false);
    m_cameraCut = true;
}

void Editor::handleInput(const platform::Input& input, u64 frameNanoseconds)
{
    if (input.wasKeyPressed(platform::Key::Escape) || m_asked)
    {
        m_playerHasInput = false;
    }
    const bool walking = m_play && m_play->isWalking();
    // The keys belong to the camera only while the mouse turns it: otherwise they are those of the windows.
    game::InputAccess access;
    access.keyboard = walking ? m_playerHasInput : m_mouseHeld;
    access.mouse = walking ? m_playerHasInput : m_mouseHeld || m_viewport.isHovered();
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
    if (!walking)
    {
        m_flyCamera.update(shownScene().camera(), game::flyCameraInput(m_actions, m_cameraActions),
                           frameNanoseconds);
    }
    if (m_play)
    {
        m_play->update(frameNanoseconds, {m_actions, m_playerActions, m_characterSettings, m_time});
    }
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
    if (m_play)
    {
        // As the game draws it, with the cells that the portals show.
        const scene::Camera& camera = m_play->scene().camera();
        m_visibleCells.update(m_play->scene().cells(), camera.position,
                              camera.projectionMatrix(aspect) * camera.viewMatrix());
        game::fillRenderView(m_play->scene(), aspect, m_view, &m_visibleCells);
    }
    else
    {
        const scene::Level& level = m_document.level();
        m_levelScene.update(level, m_library, m_lightmaps);
        if (m_preferences.markers)
        {
            addMarkers(m_debugDraw, level, m_levelScene);
        }
        addSelection(m_debugDraw, level, m_levelScene, m_selection);
        // All the cells, also those that no portal shows: the camera goes through the walls.
        game::fillRenderView(m_levelScene.scene(), aspect, m_view);
    }
    if (m_settings.lightmaps && m_settings.lightProbes)
    {
        m_lightmaps.light().lightInstances(m_view, m_library.assets());
    }
    if (m_preferences.probes && !m_lightmaps.light().probes().isEmpty())
    {
        const std::optional<u32> sphere = m_library.probeSphere();
        if (!sphere)
        {
            return false; // already logged why
        }
        game::addProbeSpheres(m_view, m_debugDraw, m_lightmaps.light().probes(), *sphere);
    }
    if (m_preferences.reflections && !m_lightmaps.light().reflectionProbes().isEmpty())
    {
        const std::optional<u32> sphere = m_library.mirrorSphere();
        if (!sphere)
        {
            return false; // already logged why
        }
        game::addReflectionSpheres(m_view, m_debugDraw, m_lightmaps.light().reflectionProbes(), *sphere);
    }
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
    return m_renderer
        ->addFrame(graph, {image, size}, m_view, m_library.assets(), m_settings, &m_debugDraw,
                   m_lightmaps.light().bakedLight())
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
            render::SystemMemoryPart{"scene", m_levelScene.scene().systemMemoryBytes() +
                                                  (m_play ? m_play->scene().systemMemoryBytes() : 0)},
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
    if (m_play)
    {
        drawPlayHint();
    }
    else
    {
        drawTools();
    }
    m_viewport.end();
    if (const std::optional<OutlinerPanel::Drop> drop = m_outliner.draw(level, m_selection))
    {
        scene::Level next = level;
        if (setParent(next, drop->nodes, drop->parent))
        {
            m_document.change(next, "Change the parent of " + describe(level, drop->nodes));
        }
    }
    m_inspector.draw(m_document, m_selection, m_meshPicker);
    drawQuestion();
    drawStatistics();
    drawBake();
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

void Editor::drawTools()
{
    const scene::Level& level = m_document.level();
    const ViewportTools::View view{level, m_levelScene, m_viewport, *m_renderer, !m_mouseHeld};
    const std::vector<NodePose> poses = m_tools.draw(view, m_selection, m_preferences.gizmo);
    if (poses.empty())
    {
        return;
    }
    constexpr std::array<std::string_view, 3> kToolNames{"Move ", "Rotate ", "Scale "}; // as MoveTool
    scene::Level next = level;
    setPoses(next, poses);
    m_document.change(next,
                      std::string(kToolNames[static_cast<usize>(m_tools.tool())]) +
                          describe(level, m_selection.roots(level)),
                      std::format("gizmo:{}", m_tools.movement()));
}

void Editor::drawPlayHint()
{
    const char* text = "Hold the right button to look around: nobody can stand here";
    if (m_play->isWalking())
    {
        if (!m_playerHasInput && m_viewport.isHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        {
            m_playerHasInput = true;
        }
        text = m_playerHasInput ? "Esc gives the mouse back" : "Click here to walk";
    }
    ImGui::SetCursorScreenPos(
        ImVec2(m_viewport.origin().x + kHintMargin, m_viewport.origin().y + kHintMargin));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_PopupBg));
    if (ImGui::BeginChild("Play", ImVec2(0.0f, 0.0f),
                          ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY |
                              ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoInputs))
    {
        ImGui::Text("%s. %s, Ctrl+P stops.", m_time.paused ? "Paused" : "Playing", text);
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void Editor::drawMenu()
{
    const auto item =
        [this](std::string label, const char* keys, ImGuiKeyChord chord, Request request, bool enabled = true)
    {
        // The keys work with the menu closed too, and not while the camera has the keyboard.
        const bool pressed = enabled && !m_mouseHeld && !m_tools.isMoving() &&
                             ImGui::Shortcut(chord, ImGuiInputFlags_RouteGlobal);
        if (pressed)
        {
            m_requests.push_back(request);
        }
        return [this, label = std::move(label), keys, request, enabled]
        {
            if (ImGui::MenuItem(label.c_str(), keys, false, enabled))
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
    const CommandHistory& history = m_document.history();
    const auto undoItem = item("Undo " + history.undoName() + "###undo", "Ctrl+Z", ImGuiMod_Ctrl | ImGuiKey_Z,
                               Request::Undo, history.canUndo());
    const auto redoItem = item("Redo " + history.redoName() + "###redo", "Ctrl+Y", ImGuiMod_Ctrl | ImGuiKey_Y,
                               Request::Redo, history.canRedo());
    const bool chosen = !m_selection.isEmpty();
    const auto duplicateItem =
        item("Duplicate", "Ctrl+D", ImGuiMod_Ctrl | ImGuiKey_D, Request::Duplicate, chosen);
    const auto deleteItem = item("Delete", "Del", ImGuiKey_Delete, Request::Delete, chosen);
    // These two also work while the game has the keys.
    if (!m_tools.isMoving())
    {
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_P, ImGuiInputFlags_RouteGlobal))
        {
            m_requests.push_back(Request::Play);
        }
        if (m_play &&
            ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_P, ImGuiInputFlags_RouteGlobal))
        {
            m_requests.push_back(Request::Pause);
        }
    }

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
    if (ImGui::BeginMenu("Edit"))
    {
        undoItem();
        redoItem();
        ImGui::Separator();
        duplicateItem();
        deleteItem();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Add"))
    {
        drawAddMenu();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Play"))
    {
        drawPlayMenu();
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
        ImGui::MenuItem("Light probes", nullptr, &m_preferences.probes);
        ImGui::SetItemTooltip("White spheres with the light that the last computation left at each place.");
        ImGui::MenuItem("Reflection probes", nullptr, &m_preferences.reflections);
        ImGui::SetItemTooltip(
            "Mirrors where the last computation drew each reflection probe from, and the box "
            "inside which the surfaces reflect it.");
        ImGui::Separator();
        m_resetLayout |= ImGui::MenuItem("Default layout");
        ImGui::EndMenu();
    }
    drawPlayButtons();
    ImGui::EndMainMenuBar();
}

void Editor::drawAddMenu()
{
    constexpr std::array<std::pair<const char*, NewNode>, 6> kItems{{
        {"Empty node", NewNode::Empty},
        {"Point light", NewNode::PointLight},
        {"Spot light", NewNode::SpotLight},
        {"Directional light", NewNode::DirectionalLight},
        {"Reflection probe", NewNode::ReflectionProbe},
        {"Start of the player", NewNode::Start},
    }};
    for (const auto& [label, what] : kItems)
    {
        if (ImGui::MenuItem(label))
        {
            addNewNode(what);
        }
    }
    if (ImGui::BeginMenu("Mesh"))
    {
        if (const CatalogMesh* const mesh = m_meshPicker.drawChoices())
        {
            addMesh(*mesh);
        }
        ImGui::EndMenu();
    }
}

void Editor::drawPlayMenu()
{
    if (ImGui::MenuItem(m_play ? "Stop" : "Play", "Ctrl+P"))
    {
        m_requests.push_back(Request::Play);
    }
    if (ImGui::MenuItem("Pause", "Ctrl+Shift+P", m_play && m_time.paused, m_play.has_value()))
    {
        m_requests.push_back(Request::Pause);
    }
    if (ImGui::MenuItem("One step", nullptr, false, m_play.has_value()))
    {
        m_requests.push_back(Request::OneStep);
    }
    ImGui::Separator();
    if (ImGui::MenuItem("From the start of the level", nullptr, !m_preferences.playFromCamera))
    {
        m_preferences.playFromCamera = false;
    }
    if (ImGui::MenuItem("From the camera", nullptr, m_preferences.playFromCamera))
    {
        m_preferences.playFromCamera = true;
    }
}

void Editor::drawPlayButtons()
{
    constexpr f32 kButtonWidth = 64.0f;
    const f32 all = 3.0f * kButtonWidth + 2.0f * ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), 0.5f * (ImGui::GetWindowWidth() - all)));
    const auto button = [this](const char* label, const char* tooltip, Request request, bool enabled)
    {
        ImGui::BeginDisabled(!enabled);
        if (ImGui::Button(label, ImVec2(kButtonWidth, 0.0f)))
        {
            m_requests.push_back(request);
        }
        ImGui::SetItemTooltip("%s", tooltip);
        ImGui::EndDisabled();
    };
    button("Play###play",
           m_preferences.playFromCamera ? "Play the level from where the camera is (Ctrl+P)"
                                        : "Play the level from its start (Ctrl+P)",
           Request::Play, !m_play);
    button(m_play && m_time.paused ? "Resume###pause" : "Pause###pause",
           "Stop the time of the game (Ctrl+Shift+P)", Request::Pause, m_play.has_value());
    button("Stop###stop", "Go back to the level (Ctrl+P)", Request::Play, m_play.has_value());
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
        ImGui::DockBuilderDockWindow(InspectorPanel::kWindowName, right);
        ImGui::DockBuilderDockWindow(render::DebugPanel::kWindowName, right);
        ImGui::DockBuilderDockWindow(BakePanel::kWindowName, right);
        ImGui::DockBuilderDockWindow(render::Console::kWindowName, below);
        ImGui::DockBuilderDockWindow(ViewportPanel::kWindowName, middle);
        ImGui::DockBuilderFinish(dockspace);
    }
    ImGui::DockSpaceOverViewport(dockspace);
}

void Editor::drawQuestion()
{
    if (m_asked && !ImGui::IsPopupOpen(kQuestionName))
    {
        ImGui::OpenPopup(kQuestionName);
    }
    const ImVec2 middle = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(middle, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(kQuestionName, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }
    ImGui::Text("%s has changes that are not saved.", m_document.name().c_str());
    bool answered = false;
    if (ImGui::Button("Save"))
    {
        m_afterSave = m_asked;
        m_requests.push_back(Request::Save);
        answered = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Don't save"))
    {
        m_discarded = m_asked;
        answered = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        answered = true;
    }
    if (answered)
    {
        m_asked.reset();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Editor::drawBake()
{
    // Beside the properties, for who has arranged the windows when this one did not exist yet.
    if (const ImGuiWindow* const inspector = ImGui::FindWindowByName(InspectorPanel::kWindowName))
    {
        ImGui::SetNextWindowDockID(inspector->DockId, ImGuiCond_FirstUseEver);
    }
    BakePanel::Status status;
    status.bake = &m_bake;
    status.obstacle = bakeObstacle();
    status.isModified = m_document.isModified();
    status.objects = m_lightmaps.objectCount();
    status.pages = m_lightmaps.pageCount();
    switch (BakePanel::draw(status, m_preferences.bakeQuality, m_settings))
    {
        case BakePanel::Action::None:
            break;
        case BakePanel::Action::Bake:
            m_requests.push_back(Request::Bake);
            break;
        case BakePanel::Action::Cancel:
            cancelBake();
            break;
    }
}

void Editor::drawStatistics()
{
    m_statistics.draw(*m_desc.device, m_settings, m_renderer->exposure(), m_renderer->imageSize());
    if (ImGui::Begin(render::DebugPanel::kWindowName))
    {
        const scene::Level& level = m_document.level();
        ImGui::Text("Level %s: %zu nodes, %zu models, %zu cells", m_document.name().c_str(),
                    level.nodes.size(), level.models.size(), level.cells.size());
        const scene::Camera& camera = shownScene().camera();
        ImGui::Text("Camera %.2f,%.2f,%.2f,%.1f,%.1f", static_cast<f64>(camera.position.x),
                    static_cast<f64>(camera.position.y), static_cast<f64>(camera.position.z),
                    static_cast<f64>(math::degrees(camera.yaw)),
                    static_cast<f64>(math::degrees(camera.pitch)));
        // Of the previous frame.
        ImGui::Text("Parts %u, culled %u; triangles %llu", m_renderer->drawCount(), m_renderer->culledCount(),
                    static_cast<unsigned long long>(m_renderer->triangleCount()));
        if (m_play)
        {
            const physics::PhysicsStats stats = m_play->physics().stats();
            ImGui::Text("Game: step %llu, bodies %u, moving %u; %.2f ms",
                        static_cast<unsigned long long>(m_play->clock().stepCount()), stats.bodyCount,
                        stats.activeBodyCount, m_play->milliseconds());
        }
    }
    ImGui::End();
}

} // namespace kay::editor
