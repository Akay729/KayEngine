// SPDX-License-Identifier: MIT
// KayEngine sandbox: opens a window and draws a glTF scene (--scene), the sphere grid that checks the
// materials (--scene spheres), a place to try the physics (--scene physics) or a textured cube, over a
// background that slowly changes color. All of them are scene assets (SceneSetup.h): the meshes, materials
// and images go to the GPU (render::GpuAssets), and a scene::Scene places them and holds the lights and the
// camera. Every frame what render draws is copied out of the scene into a render::RenderView
// (kay/game/SceneView.h), and render::Renderer adds the standard frame to the render graph, ending in the
// backbuffer: the pass "GBuffer" draws the RenderView into the G-buffer, at the resolution of the settings;
// the passes "AmbientOcclusion" and "AmbientOcclusionFilter", at half resolution between
// "AmbientOcclusionDepth" and "AmbientOcclusionUpsample", compute from it how much of the ambient light
// reaches each pixel; the pass "Lighting" adds to its hdr target the light of the scene's lights and of a
// uniform ambient light; the pass "Exposure" measures how bright hdr is, and the pass "Tonemap" brings it
// onto the backbuffer, or, to inspect the G-buffer, the image of the pass "GBufferView". The sandbox adds the
// pass "ImGui", which draws two windows over it. The debug panel shows the frame rate and the CPU and GPU
// times of the frame and of each pass, the parts of the meshes drawn and culled, the lights, and changes the
// settings (vsync, anisotropy, resolution, the view of the G-buffer, the frustum culling, the exposure and
// the tonemapping, the emitted and the ambient light with its occlusion, the passes "GBuffer",
// "AmbientOcclusion" and "Lighting"). The window "Scene" (SceneWindow.h) changes the lights of the scene and
// saves them into a file beside it; a scene without lights gets a directional light from above
// (SceneLights.h). The console (F2) shows the log and changes the same settings by name, as --set does. What
// moves in the scene (--spin) advances in fixed steps and is drawn between the last two (GameLoop.h). A free
// camera explores the scene with a gamepad, or with mouse and keyboard when ImGui does not want them
// (PlayerInput.h); P starts walking in it, in first or in third person (Player.h). The title shows the frame
// rate and the times of the frame. F5 rebuilds the shaders and reloads the pipelines without restarting.

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <functional>
#include <iterator>
#include <limits>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <imgui.h>

#include "CameraPath.h"
#include "ContentReloader.h"
#include "DebugShapes.h"
#include "FrameStatistics.h"
#include "GameAudio.h"
#include "GameEvents.h"
#include "GameLoop.h"
#include "Multiplayer.h"
#include "PhysicsScene.h"
#include "Player.h"
#include "PlayerInput.h"
#include "QualitySection.h"
#include "SceneLights.h"
#include "SceneLoader.h"
#include "ScenePhysics.h"
#include "SceneSetup.h"
#include "SceneSounds.h"
#include "SceneWindow.h"
#include "SharedGame.h"
#include "TextureSection.h"
#include "kay/assets/CookedIndex.h"
#include "kay/core/CVar.h"
#include "kay/core/CrashHandler.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/LogFile.h"
#include "kay/core/LogHistory.h"
#include "kay/core/Memory.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/core/Version.h"
#include "kay/game/CharacterSettings.h"
#include "kay/game/FixedStepClock.h"
#include "kay/game/FlyCamera.h"
#include "kay/game/GameCVars.h"
#include "kay/game/LevelLight.h"
#include "kay/game/ProbeSpheres.h"
#include "kay/game/QualityControl.h"
#include "kay/game/SceneBodies.h"
#include "kay/game/SceneView.h"
#include "kay/game/TextureStreamer.h"
#include "kay/import/LightsFile.h"
#include "kay/io/FileSystem.h"
#include "kay/io/SettingsFile.h"
#include "kay/math/Math.h"
#include "kay/physics/CollisionShape.h"
#include "kay/physics/PhysicsLibrary.h"
#include "kay/physics/PhysicsWorld.h"
#include "kay/platform/Input.h"
#include "kay/platform/Platform.h"
#include "kay/platform/Process.h"
#include "kay/platform/Window.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/Console.h"
#include "kay/render/DebugDraw.h"
#include "kay/render/DebugDrawPass.h"
#include "kay/render/DebugPanel.h"
#include "kay/render/GBufferPass.h"
#include "kay/render/GpuAssets.h"
#include "kay/render/ImGuiRenderer.h"
#include "kay/render/RenderCVars.h"
#include "kay/render/RenderGraph.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"
#include "kay/render/Renderer.h"
#include "kay/render/TexturePool.h"
#include "kay/rhi/CommandList.h"
#include "kay/rhi/Device.h"
#include "kay/scene/Camera.h"
#include "kay/scene/Level.h"
#include "kay/scene/Scene.h"
#include "kay/scene/VisibleCells.h"

#ifndef KAY_CMAKE_COMMAND
#    error "KAY_CMAKE_COMMAND must name the cmake program (defined in sandbox/CMakeLists.txt)"
#endif
#ifndef KAY_BUILD_DIR
#    error "KAY_BUILD_DIR must name the build folder (defined in sandbox/CMakeLists.txt)"
#endif
#ifndef KAY_CONTENT_DIR
#    error "KAY_CONTENT_DIR must name the repository's content folder (defined in sandbox/CMakeLists.txt)"
#endif

namespace
{

using kay::f32;
using kay::f64;
using kay::u16;
using kay::u32;
using kay::u64;
using kay::usize;
using kay::io::FileSystem;
using kay::io::MountAccess;
using kay::io::SettingsFile;
using kay::math::Mat4;
using kay::math::Vec3;
using kay::platform::Extent2D;
using kay::platform::Input;
using kay::platform::Key;
using kay::platform::Platform;
using kay::platform::PlatformDesc;
using kay::platform::Process;
using kay::platform::Window;
using kay::platform::WindowDesc;
using kay::render::AmbientOcclusionPass;
using kay::render::AmbientOcclusionQuality;
using kay::render::AmbientOcclusionSettings;
using kay::render::AntiAliasing;
using kay::render::Console;
using kay::render::DebugDrawPass;
using kay::render::DebugPanel;
using kay::render::ExposureMode;
using kay::render::ExposureReading;
using kay::render::ExposureSettings;
using kay::render::FrameFigures;
using kay::render::FrameRateLimit;
using kay::render::GBufferView;
using kay::render::GpuAssets;
using kay::render::GraphTexture;
using kay::render::ImGuiRenderer;
using kay::render::MsaaSettings;
using kay::render::Quality;
using kay::render::Renderer;
using kay::render::RenderGraph;
using kay::render::RenderSettings;
using kay::render::ShadowFilter;
using kay::render::ShadowSettings;
using kay::render::SystemMemoryPart;
using kay::render::TexturePool;
using kay::render::Tonemapper;
using kay::rhi::CommandList;
using kay::rhi::Device;
using kay::rhi::DeviceDesc;
using kay::sandbox::CameraPath;
using kay::sandbox::ContentReloader;
using kay::sandbox::FrameStatistics;
using kay::sandbox::GameAudio;
using kay::sandbox::GameLoop;
using kay::sandbox::Multiplayer;
using kay::sandbox::PassTimes;
using kay::sandbox::PhysicsPlayground;
using kay::sandbox::Player;
using kay::sandbox::PlayerInput;
using kay::sandbox::PlayerView;
using kay::sandbox::SceneLoader;
using kay::sandbox::SceneSetup;
using kay::sandbox::SceneWindow;
using kay::scene::Camera;

constexpr f64 kBytesPerMiB = 1024.0 * 1024.0;
// Of user:/settings.json: raised when a variable changes name or meaning (SettingsFileDesc::version).
constexpr u32 kSettingsVersion = 1;

// Where the scenes and the images of content/ are read from (--content).
enum class ContentFrom : kay::u8
{
    Package, // what kay-cook made, in the package beside the program
    Cooked,  // the same, in its folder
    Source,
};
constexpr ContentFrom kDefaultContent = KAY_CONTENT_IN_PACKAGE ? ContentFrom::Package : ContentFrom::Cooked;

constexpr const char* kUsage =
    "Usage: kay-sandbox [--level NAME | --scene FILE|spheres|physics] [--content package|cooked|source]\n"
    "                   [--loading "
    "stream|wait]\n"
    "                   [--watch on|off] [--frames N]\n"
    "                   [--preset NAME] [--measure-gpu]\n"
    "                   [--no-vsync] [--fps-limit N|display] [--no-interface] [--resolution PERCENT]\n"
    "                   [--dynamic-resolution on|off] [--view NAME]\n"
    "                   [--ambient-occlusion LEVEL] [--lights N] [--exposure auto|camera|EV] [--tonemapper "
    "NAME] [--aa NAME]\n"
    "                   [--no-culling] [--camera X,Y,Z[,YAW,PITCH]] [--camera-move X,Y,Z[,YAW]]\n"
    "                   [--camera-path FILE] [--record-path FILE] [--csv FILE]\n"
    "                   [--player first|third] [--spin DEGREES] [--host [PORT] | --join ADDRESS|lan]\n"
    "                   [--debug-draw LIST] [--shadow NAME] [--shadow-map SIZE] [--window WIDTHxHEIGHT]\n"
    "                   [--audio on|off] [--sound EVENT]\n"
    "                   [--threads N] [--copies N] [--set NAME=VALUE]... [--settings on|off]\n"
    "                   [--capture FILE] [--wait-for-profiler] [--version] [--help]\n"
    "\n"
    "  --level NAME    open a level instead of the cube: NAME is that of a file in content/levels/, with or\n"
    "                  without its .level.json, or a path. Its meshes are those of the glTF files it names,\n"
    "                  and \"Save lights\" in the window Scene writes its lights into it\n"
    "  --scene FILE    draw a glTF scene (.gltf or .glb) instead of the cube: FILE is a path, or the name\n"
    "                  of a file in content/scenes/ next to the program, where the build copies the scenes\n"
    "                  of content/scenes/ (see its README.md for the test room). The lights that the\n"
    "                  window Scene has saved beside it, in NAME.lights.gltf, replace those of the scene\n"
    "  --content package|cooked|source\n"
    "                  read what kay-cook made of the scenes and of the images of content/, from the "
    "package\n"
    "                  content.kpak next to the program (default in the release build) or from its folder\n"
    "                  (default in the others), or read their sources, to compare them. A scene given by "
    "its\n"
    "                  path is always read from its source\n"
    "  --loading stream|wait\n"
    "                  load a cooked scene while the frames go on, each mesh and texture appearing when it\n"
    "                  is there (default), or all of it before the first frame (default with --frames, so\n"
    "                  that captures and measurements are of the whole scene)\n"
    "  --watch on|off  when a source of the content that is drawn is saved, cook it again and show the\n"
    "                  images and the materials that have changed: on without --frames, off with it. Only\n"
    "                  with --content cooked, where the sandbox was built\n"
    "  --scene spheres draw the sphere grid, the check of the materials: from left to right the spheres get\n"
    "                  rougher, from the bottom to the top more metallic\n"
    "  --scene physics draw a place to try the physics: crates that fall, solids that roll down a ramp and\n"
    "                  a platform that carries what is on it. The left button of the mouse, or F, throws a\n"
    "                  ball from the camera, R puts everything back\n"
    "  --copies N      draw the cube (1 to 20000), or the sphere grid (1 to 408), N times side by side, to\n"
    "                  measure what the CPU spends on many draws\n"
    "  --frames N      exit after N frames and print statistics of the frame, CPU and GPU times, and of\n"
    "                  the GPU and CPU time of each pass; exit code 1 if Vulkan reported validation or\n"
    "                  loader messages, or the video memory went over the budget simulated with\n"
    "                  KAY_VRAM_BUDGET_MB\n"
    "  --preset NAME   the quality of the image: low, medium, high or ultra, for this run only, or auto, "
    "the\n"
    "                  one for this GPU, which is the default without --frames: the list of the GPUs knows\n"
    "                  it, or the sandbox tries them for a few seconds\n"
    "  --measure-gpu   try every preset on this GPU, put the times and the preset that suits it in the list\n"
    "                  of the GPUs, content/settings/gpus.json of the sources, and exit\n"
    "  --no-vsync      present as fast as possible instead of in step with the display\n"
    "  --fps-limit N|display\n"
    "                  begin at most N frames per second (10 to 1000), or as many as the refresh rate of\n"
    "                  the display; with --no-vsync it replaces vsync where the window system slows it\n"
    "                  down, as KWin does while the screen is shared\n"
    "  --no-interface  start with the ImGui interface hidden, as after F1\n"
    "  --resolution PERCENT\n"
    "                  draw the 3D image at PERCENT of each side of the window, from 25 to 200 (default\n"
    "                  100); above 100 every pixel is the average of more than one (SSAA). The debug\n"
    "                  panel changes it too\n"
    "  --dynamic-resolution on|off\n"
    "                  make the 3D image smaller, down to half of each side, when the GPU does not draw\n"
    "                  60 frames per second, and larger again when it does: on by default, off with\n"
    "                  --frames and with --resolution, which is then the largest size\n"
    "  --view NAME     show a target of the G-buffer instead of the final image: final (default), albedo,\n"
    "                  map-occlusion, ambient-occlusion, normal, roughness, metallic, depth, shadow-map,\n"
    "                  velocity, msaa-edges (in red the pixels whose samples the MSAA computes one by one),\n"
    "                  light-count (how many lights each pixel computes: blue 1, green 4, yellow 16, red 64\n"
    "                  or more), lightmap-uv (the texels of the lightmaps as a checkerboard, dark red\n"
    "                  where a mesh has none) or lightmap (their light, as on white surfaces, black\n"
    "                  where there is none); the debug panel changes it too\n"
    "  --ambient-occlusion LEVEL\n"
    "                  quality of the ambient occlusion: off, low, medium, high or ultra, with -half\n"
    "                  after it to compute it at half resolution (default: high-half); without, at full\n"
    "                  resolution. The debug panel changes it too\n"
    "  --lights N      put N point lights (1 to 64) around the point where the camera starts, in place of\n"
    "                  those of the scene: they light everything the camera sees there, to measure the pass\n"
    "                  Lighting with as many lights. Without them, a scene with no lights gets a\n"
    "                  directional light from above\n"
    "  --exposure auto|camera|EV\n"
    "                  how bright the image is: auto measures it and adapts over time, as the eye does\n"
    "                  (default for a scene file); camera follows the aperture, the shutter time and the\n"
    "                  ISO of the camera, f/2.8, 1/60 s and ISO 800 (default without a file of --scene);\n"
    "                  a number from -8 to 17.5 is a fixed exposure value at ISO 100: 6 for a room in the\n"
    "                  evening, 15 for a sunny day. The debug panel changes it too\n"
    "  --tonemapper NAME\n"
    "                  the curve that brings the bright colors within those of the screen: pbr-neutral\n"
    "                  (default), aces or none; the debug panel changes it too\n"
    "  --aa NAME       the antialiasing: taa (default), the temporal one, which blends each frame with\n"
    "                  the ones before; msaa, with 4 samples per pixel, or msaa2, msaa4, msaa8 (the\n"
    "                  nearest count the GPU supports); fxaa, a filter over the finished image, the\n"
    "                  cheapest; smaa, a sharper one; fsr3, AMD's FSR 3.1, which starts from fewer pixels\n"
    "                  (--resolution); sgsr2, Qualcomm's SGSR 2, lighter than fsr3; or none, for the raw "
    "image; the debug panel changes it\n"
    "                  too\n"
    "  --no-culling    draw what is outside the view of the camera, and in the rooms it does not see, too,\n"
    "                  to measure what leaving it out saves: the image is the same; the debug panel\n"
    "                  changes it too\n"
    "  --camera X,Y,Z[,YAW,PITCH]\n"
    "                  start from this point, in meters, looking where the angles say, in degrees: with "
    "0,0,\n"
    "                  the default, along -Z; a positive yaw turns left, a positive pitch looks up. The\n"
    "                  sandbox logs the camera in this form when it exits, and the debug panel shows it\n"
    "  --camera-move X,Y,Z[,YAW]\n"
    "                  move the camera this far at every frame, in meters along the axes of the scene,\n"
    "                  and turn it YAW degrees to the left: with --frames every run ends at the same\n"
    "                  place, for captures and measurements with the camera moving. With --player, who\n"
    "                  walks goes that way instead, as fast as with the keys and as far as the walls allow\n"
    "  --camera-path FILE\n"
    "                  move the camera along a path that --record-path recorded, and exit at its end. Every\n"
    "                  frame moves the camera and the game on by a sixtieth of a second, however long it\n"
    "                  takes: every run draws the same images. It counts as --frames with as many frames\n"
    "                  as the path has\n"
    "  --record-path FILE\n"
    "                  write the way of the camera into FILE at exit, from when it first moves\n"
    "  --csv FILE      with --frames or --camera-path: write the times, the memory and the GPU of the run\n"
    "                  into FILE, a line for each figure\n"
    "  --player first|third\n"
    "                  start walking on the floor under the camera, in first or in third person, as the key "
    "P\n"
    "                  does. Exit code 1 if nobody can stand there\n"
    "  --host [PORT]   let others enter this session, at PORT (default 27182, UDP; 0: one that is free). "
    "Who\n"
    "                  plays the same scene with the same version of the sandbox can, up to 4 in all\n"
    "  --join ADDRESS|lan\n"
    "                  enter the session of another sandbox: at an address, such as 192.168.1.7 or\n"
    "                  192.168.1.7:5000, or the first one found on the local network. The section Network\n"
    "                  of the panel does both too, and shows the players\n"
    "  --spin DEGREES  turn every object of the scene on itself, by DEGREES every second (up to 3600; below "
    "0\n"
    "                  to the right): something that moves in the fixed steps of the game, which the "
    "section\n"
    "                  Game of the debug panel pauses and slows down. With --capture or --camera-path a\n"
    "                  frame is one step long, however long it takes, so that images can be compared\n"
    "  --debug-draw LIST\n"
    "                  draw these shapes over the image, names separated by commas: boxes (of the parts\n"
    "                  of the meshes: green drawn, red left out by the culling), culling (the frustum of\n"
    "                  the culling, while it is frozen), lights, cells (the rooms of a level and the\n"
    "                  portals between them, the one of the camera in white), collision (the shapes of\n"
    "                  the physics around the camera: blue what never moves, yellow what the game moves,\n"
    "                  green what the physics moves, cyan what sleeps), probes (the light probes around\n"
    "                  the camera, in a level that kay-bake has lit: white spheres with the light of\n"
    "                  each), reflections (its reflection probes: a mirror where each was drawn from,\n"
    "                  and the box of the surfaces that reflect it), or all; the debug panel changes them "
    "too\n"
    "  --shadow NAME   the spot light named NAME casts the shadow, in place of the one the file of the\n"
    "                  lights names; the window \"Scene\" chooses it too. Exit code 1 if there is none\n"
    "  --shadow-map SIZE\n"
    "                  side of the shadow map: 512, 1024 or 2048 (default), with -single after it to filter\n"
    "                  it with one sample instead of 3x3 (1024-single); the debug panel changes it too\n"
    "  --window WIDTHxHEIGHT\n"
    "                  open the window at this size, in window coordinates, each side from 320 to 7680\n"
    "                  (default 1280x720): 2560x1440 for the measurements on the reference GPU\n"
    "  --audio on|off  play the sounds on the output device of the system: on without --frames, off with\n"
    "                  it. When it is off they play to nothing, at the same pace\n"
    "  --sound EVENT   play a sound event at the start, by its name in content/sounds/sandbox.sounds.json,\n"
    "                  such as Test.Bell. Exit code 1 if there is none. The section Audio of the debug "
    "panel\n"
    "                  plays them all, and has the volumes\n"
    "  --threads N     the threads of the job system, this one included, from 1 to 256 (default: one per\n"
    "                  hardware thread): with 1 the images of a scene are decoded one after the other,\n"
    "                  and one thread records the frame, to compare the times\n"
    "  --set NAME=VALUE\n"
    "                  change a variable of the engine before the start, such as r.vsync=off or\n"
    "                  r.exposure.mode=camera; it can be repeated, and comes after the other options. The\n"
    "                  console (F2) shows them all with the command list. Exit code 1 if the variable does\n"
    "                  not exist or does not take the value\n"
    "  --settings on|off\n"
    "                  start with the settings of the last run, and remember those changed in this one: on\n"
    "                  without --frames, off with it, so that measurements and captures always start from\n"
    "                  the same settings. What the options change is not remembered\n"
    "  --capture FILE  at exit, write the last frame as the window shows it, without the interface, to FILE\n"
    "                  as a binary PPM. The background then keeps one color, so that captures can be\n"
    "                  compared\n"
    "  --wait-for-profiler\n"
    "                  start only when a profiler has connected, so that it sees the loading too; Ctrl+C\n"
    "                  gives up. Only in the builds with Tracy (the profile preset)\n"
    "  --version       show the version and the git commit of the build, and exit\n"
    "  --help          show this help and exit\n"
    "\n"
    "Controls: hold the right mouse button to look around; W A S D to move, Q and E to go down and up,\n"
    "Shift to go faster. With a gamepad: the right stick looks around, the left one moves and, pressed,\n"
    "goes faster, the triggers go down and up. P, or Back on the gamepad, starts walking, and stops: the\n"
    "mouse then turns the view without a button, W A S D walk, Shift runs, Space jumps, C or Ctrl crouches,\n"
    "E shows what is in front, V goes from first to third person and Tab frees the mouse for the panel;\n"
    "on the gamepad South jumps, East crouches, West shows what is in front and the right stick, pressed,\n"
    "changes the view. The command input.bind of the console changes them all.\n"
    "Space brightens the background; Esc quits. The ImGui windows take the mouse and the keyboard while\n"
    "the cursor is over them or a text field is active; F1 hides and shows them. F2 opens and closes the\n"
    "console: the log, and the variables of --set, to read and change. The debug panel changes vsync, the\n"
    "frame limit, anisotropy, the resolution of the 3D image, the view of the G-buffer, the frustum\n"
    "culling, the exposure and the tonemapping, the antialiasing, the emitted and the ambient light with\n"
    "its occlusion, how the mouse and the sticks feel, and turns the passes \"GBuffer\",\n"
    "\"AmbientOcclusion\" and \"Lighting\" off; the window Scene, at the top right, changes the lights and\n"
    "saves them. F5 rebuilds the shaders with the build folder the sandbox comes from and reloads the\n"
    "pipelines whose SPIR-V has changed; the panel shows the compiler's errors.\n";

// Pause after an iteration that drew nothing (minimized window, no swapchain image), so the loop does not
// spin. Drawn frames need no pause: vsync or the frame-rate limit paces the loop, or nothing does, on
// purpose, to measure.
constexpr std::chrono::milliseconds kIdleSleep{16};
// --wait-for-profiler: how often it looks for the profiler.
constexpr std::chrono::milliseconds kProfilerPollInterval{10};
// Frame times kept for the statistics of --frames, at most.
constexpr usize kMaxFrameTimes = 1'000'000;

// Smallest value of --resolution.
constexpr u64 kMinResolutionPercent = 25;
constexpr u64 kMaxResolutionPercent = 200;
// Largest value of --lights: as many as the list of a cluster holds by default (LightClusterSettings), since
// these lights reach every cluster.
constexpr u64 kMaxCircleLights = 64;
// --threads: the most threads the job system is given.
constexpr u64 kMaxThreads = 256;
// Range of each side of --window, in window coordinates.
constexpr u64 kMinWindowSide = 320;
constexpr u64 kMaxWindowSide = 7680;
// RenderSettings::emissiveScale for the scene files: the glTF files that programs without an exposure
// write give their lamps an emissive color of 1, the white of the screen. 100 cd/m² is that of a screen. Not
// for those that say how bright their lamps are (SceneSetup.h, givesLuminances).
constexpr f32 kSceneEmissiveScale = 100.0f;
// Height of the panel's box with the output of a failed shader build, in pixels.
constexpr f32 kShaderErrorsHeight = 200.0f;
static_assert(static_cast<f32>(kMinResolutionPercent) == RenderSettings::kMinResolutionScale * 100.0f &&
              static_cast<f32>(kMaxResolutionPercent) == RenderSettings::kMaxResolutionScale * 100.0f);

// --camera: where the camera starts, in place of the view that the scene gives it.
struct CameraStart
{
    Vec3 position{0.0f};
    f32 yawDegrees = 0.0f;
    f32 pitchDegrees = 0.0f;
};

// --camera-move: how far the camera moves at every frame drawn.
struct CameraMove
{
    Vec3 step{0.0f};
    f32 yawDegrees = 0.0f;
};

struct Options
{
    // The settings with an option of their own (applyOptions): empty where the option is not given, which
    // leaves the setting as it is.
    std::optional<Quality> quality; // --preset low, medium, high or ultra
    bool automaticQuality = false;  // --preset auto
    bool measureGpu = false;
    std::optional<bool> vsync;
    std::optional<u64> resolutionPercent; // RenderSettings::resolutionScale, in percent
    std::optional<FrameRateLimit> frameRateLimit;
    std::optional<u32> customFrameRate; // for FrameRateLimit::Custom
    std::optional<GBufferView> view;
    std::optional<bool> ambientOcclusion; // --ambient-occlusion: false for "off"
    std::optional<AmbientOcclusionQuality> ambientOcclusionQuality;
    std::optional<bool> ambientOcclusionHalf;
    std::optional<ExposureMode> exposureMode;
    std::optional<f32> ev100; // for ExposureMode::Manual
    std::optional<Tonemapper> tonemapper;
    std::optional<AntiAliasing> antiAliasing; // --aa
    std::optional<u32> msaaSamples;           // --aa msaa, msaa2, msaa4 or msaa8
    std::optional<bool> frustumCulling;       // --no-culling
    std::optional<u32> shadowResolution;      // --shadow-map
    std::optional<ShadowFilter> shadowFilter;

    u64 frameLimit = std::numeric_limits<u64>::max(); // default: run until the window closes
    // --settings: whether the settings of the last run are read, and those of this one remembered. Without
    // it, not with --frames: a measurement or a capture must not depend on what was chosen before.
    std::optional<bool> rememberSettings;
    bool interfaceShown = true;
    std::string scene; // --scene (sandbox::setUpScene): empty for the cube
    std::string level; // --level (sandbox::setUpLevel): empty for none, and then --scene is
    ContentFrom content = kDefaultContent;
    // --loading: whether a cooked scene loads while the frames go on, or before the first. Without it, only
    // without --frames: a measurement or a capture is of the whole scene.
    std::optional<bool> streamScene;
    std::optional<bool> dynamicResolution; // --dynamic-resolution: without it, off with a fixed resolution
    std::optional<bool> watchContent;      // --watch: without it, only without --frames
    std::optional<CameraStart> camera;
    std::optional<CameraMove> cameraMove;
    std::optional<PlayerView> player;       // --player
    std::optional<bool> audio;              // --audio: without it, only without --frames
    std::string sound;                      // --sound: an event, empty for none
    f32 spin = 0.0f;                        // --spin, in degrees per second: 0 without it
    std::optional<u16> hostPort;            // --host
    std::string join;                       // --join: an address or "lan", empty for none
    kay::sandbox::DebugShapes debugShapes;  // --debug-draw
    std::optional<std::string> shadowLight; // --shadow: the name of the spot light that casts the shadow
    u32 circleLights = 0;                   // --lights: 0 for none
    u32 threads = 0;                        // --threads: the job system's, 0 for one per hardware thread
    u32 copies = 1;                         // --copies
    u32 windowWidth = 1280;                 // --window, in window coordinates
    u32 windowHeight = 720;
    std::filesystem::path capturePath; // --capture: empty for none
    std::filesystem::path cameraPath;  // --camera-path: empty for none
    std::filesystem::path recordPath;  // --record-path: empty for none
    std::filesystem::path csvPath;     // --csv: empty for none
    bool waitForProfiler = false;      // --wait-for-profiler
    // --set, in order: the names and the values of the variables, checked by the registry.
    std::vector<std::pair<std::string, std::string>> variables;
    bool showHelp = false;
    bool showVersion = false;
};

// Parses a non-negative decimal integer; the whole text must be the number.
[[nodiscard]] std::optional<u64> parseCount(std::string_view text)
{
    u64 value = 0;
    const char* const last = text.data() + text.size();
    const auto [parsedEnd, errorCode] = std::from_chars(text.data(), last, value);
    if (errorCode != std::errc{} || parsedEnd != last)
    {
        return std::nullopt;
    }
    return value;
}

// Parses a decimal number, such as 6, -2 or 5.5; the whole text must be the number. Infinity and NaN are not.
[[nodiscard]] std::optional<f32> parseNumber(std::string_view text)
{
    f32 value = 0.0f;
    const char* const last = text.data() + text.size();
    const auto [parsedEnd, errorCode] = std::from_chars(text.data(), last, value, std::chars_format::fixed);
    if (errorCode != std::errc{} || parsedEnd != last || !std::isfinite(value))
    {
        return std::nullopt;
    }
    return value;
}

// Parses numbers with a comma between them into `numbers`, and returns how many there were: nullopt if one is
// not a number or they are more than `numbers` holds.
template <usize Size>
[[nodiscard]] std::optional<usize> parseNumbers(std::string_view text, std::array<f32, Size>& numbers)
{
    usize count = 0;
    for (;;)
    {
        const usize comma = text.find(',');
        const std::optional<f32> number = parseNumber(text.substr(0, comma));
        if (!number || count == numbers.size())
        {
            return std::nullopt;
        }
        numbers[count++] = *number;
        if (comma == std::string_view::npos)
        {
            return count;
        }
        text.remove_prefix(comma + 1);
    }
}

// Parses the value of --camera-move: three numbers, or four, with a comma between them.
[[nodiscard]] std::optional<CameraMove> parseCameraMove(std::string_view text)
{
    std::array<f32, 4> numbers{};
    const std::optional<usize> count = parseNumbers(text, numbers);
    if (!count || *count < 3)
    {
        return std::nullopt;
    }
    return CameraMove{Vec3(numbers[0], numbers[1], numbers[2]), numbers[3]};
}

// Parses the value of --camera: three numbers, or five, with a comma between them.
[[nodiscard]] std::optional<CameraStart> parseCamera(std::string_view text)
{
    std::array<f32, 5> numbers{};
    const std::optional<usize> parsed = parseNumbers(text, numbers);
    if (!parsed)
    {
        return std::nullopt;
    }
    const usize count = *parsed;
    // The camera cannot look straight up or down.
    constexpr f32 kMaxPitchDegrees = kay::math::degrees(kay::scene::kMaxPitch);
    if ((count != 3 && count != 5) || std::abs(numbers[4]) > kMaxPitchDegrees)
    {
        return std::nullopt;
    }
    return CameraStart{Vec3(numbers[0], numbers[1], numbers[2]), numbers[3], numbers[4]};
}

// Returns nullopt on a usage error, after printing the reason to stderr.
[[nodiscard]] std::optional<Options> parseOptions(int argc, char** argv)
{
    Options options;
    for (int i = 1; i < argc; ++i)
    {
        const std::string_view argument = argv[i];
        if (argument == "--help")
        {
            options.showHelp = true;
            return options;
        }
        if (argument == "--version")
        {
            options.showVersion = true;
            return options;
        }
        if (argument == "--preset")
        {
            const std::string_view value = i + 1 < argc ? argv[i + 1] : "";
            const auto named =
                std::ranges::find_if(kay::render::kQualities, [value](Quality quality)
                                     { return kay::cvarValueName(toString(quality)) == value; });
            options.automaticQuality = value == "auto";
            if (named != kay::render::kQualities.end())
            {
                options.quality = *named;
            }
            else if (!options.automaticQuality)
            {
                std::fputs("kay-sandbox: --preset needs low, medium, high, ultra or auto\n", stderr);
                return std::nullopt;
            }
            ++i;
            continue;
        }
        if (argument == "--measure-gpu")
        {
            options.measureGpu = true;
            continue;
        }
        if (argument == "--no-vsync")
        {
            options.vsync = false;
            continue;
        }
        if (argument == "--no-interface")
        {
            options.interfaceShown = false;
            continue;
        }
        if (argument == "--audio")
        {
            const std::string_view value = i + 1 < argc ? argv[i + 1] : "";
            if (value != "on" && value != "off")
            {
                std::fputs("kay-sandbox: --audio needs on or off\n", stderr);
                return std::nullopt;
            }
            ++i;
            options.audio = value == "on";
            continue;
        }
        if (argument == "--sound")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --sound needs the name of an event\n", stderr);
                return std::nullopt;
            }
            options.sound = argv[++i];
            continue;
        }
        if (argument == "--settings")
        {
            const std::string_view value = i + 1 < argc ? argv[i + 1] : "";
            if (value != "on" && value != "off")
            {
                std::fputs("kay-sandbox: --settings needs on or off\n", stderr);
                return std::nullopt;
            }
            ++i;
            options.rememberSettings = value == "on";
            continue;
        }
        if (argument == "--wait-for-profiler")
        {
            options.waitForProfiler = true;
            continue;
        }
        if (argument == "--no-culling")
        {
            options.frustumCulling = false;
            continue;
        }
        if (argument == "--debug-draw")
        {
            const std::optional<kay::sandbox::DebugShapes> shapes =
                i + 1 < argc ? kay::sandbox::parseDebugShapes(argv[i + 1]) : std::nullopt;
            if (!shapes)
            {
                std::fputs("kay-sandbox: --debug-draw needs a list of boxes, culling, lights, cells, "
                           "collision, probes, reflections or all, separated by commas\n",
                           stderr);
                return std::nullopt;
            }
            ++i;
            options.debugShapes = *shapes;
            continue;
        }
        if (argument == "--shadow")
        {
            if (i + 1 >= argc || argv[i + 1][0] == '\0')
            {
                std::fputs("kay-sandbox: --shadow needs the name of a spot light\n", stderr);
                return std::nullopt;
            }
            options.shadowLight = argv[++i];
            continue;
        }
        if (argument == "--shadow-map")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --shadow-map needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            std::string_view size = argv[i];
            constexpr std::string_view kSingle = "-single";
            const bool single = size.ends_with(kSingle);
            if (single)
            {
                size.remove_suffix(kSingle.size());
            }
            const std::optional<u64> side = parseCount(size);
            if (!side ||
                std::ranges::find(ShadowSettings::kResolutions, *side) == ShadowSettings::kResolutions.end())
            {
                std::fprintf(
                    stderr,
                    "kay-sandbox: invalid shadow map '%s': give 512, 1024 or 2048, with -single after "
                    "it for the filter with one sample\n",
                    argv[i]);
                return std::nullopt;
            }
            options.shadowResolution = static_cast<u32>(*side);
            options.shadowFilter = single ? ShadowFilter::Single : ShadowFilter::Pcf3x3;
            continue;
        }
        if (argument == "--camera")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --camera needs a position\n", stderr);
                return std::nullopt;
            }
            ++i;
            options.camera = parseCamera(argv[i]);
            if (!options.camera)
            {
                std::fprintf(
                    stderr,
                    "kay-sandbox: invalid camera '%s': give X,Y,Z in meters, or X,Y,Z,YAW,PITCH with "
                    "the angles in degrees and the pitch from -89 to 89\n",
                    argv[i]);
                return std::nullopt;
            }
            continue;
        }
        if (argument == "--camera-move")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --camera-move needs a step\n", stderr);
                return std::nullopt;
            }
            ++i;
            options.cameraMove = parseCameraMove(argv[i]);
            if (!options.cameraMove)
            {
                std::fprintf(
                    stderr,
                    "kay-sandbox: invalid camera step '%s': give X,Y,Z in meters, or X,Y,Z,YAW with the "
                    "yaw in degrees\n",
                    argv[i]);
                return std::nullopt;
            }
            continue;
        }
        if (argument == "--player")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --player needs a view\n", stderr);
                return std::nullopt;
            }
            ++i;
            options.player = kay::sandbox::parsePlayerView(argv[i]);
            if (!options.player)
            {
                std::fprintf(stderr, "kay-sandbox: invalid view '%s': give first or third\n", argv[i]);
                return std::nullopt;
            }
            continue;
        }
        if (argument == "--spin")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --spin needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            const std::optional<f32> degrees = parseNumber(argv[i]);
            if (!degrees || std::abs(*degrees) > kay::sandbox::kMaxSpin)
            {
                std::fprintf(stderr,
                             "kay-sandbox: invalid spin '%s': give the degrees per second, from -%g to %g\n",
                             argv[i], static_cast<f64>(kay::sandbox::kMaxSpin),
                             static_cast<f64>(kay::sandbox::kMaxSpin));
                return std::nullopt;
            }
            options.spin = *degrees;
            continue;
        }
        if (argument == "--host")
        {
            options.hostPort = kay::net::kDefaultPort;
            // The port is the next argument, unless that is another option.
            if (i + 1 < argc && !std::string_view(argv[i + 1]).starts_with("--"))
            {
                ++i;
                const std::optional<u64> port = parseCount(argv[i]);
                if (!port || *port > std::numeric_limits<u16>::max())
                {
                    std::fprintf(stderr, "kay-sandbox: invalid port '%s': give a number from 0 to 65535\n",
                                 argv[i]);
                    return std::nullopt;
                }
                options.hostPort = static_cast<u16>(*port);
            }
            continue;
        }
        if (argument == "--join")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --join needs an address, or 'lan'\n", stderr);
                return std::nullopt;
            }
            ++i;
            options.join = argv[i];
            if (options.join != Multiplayer::kAnyLocalGame && !kay::net::Address::parse(options.join))
            {
                std::fprintf(stderr,
                             "kay-sandbox: invalid address '%s': give one such as 192.168.1.7 or "
                             "192.168.1.7:5000, or 'lan' for the local network\n",
                             argv[i]);
                return std::nullopt;
            }
            continue;
        }
        if (argument == "--fps-limit")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --fps-limit needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            if (std::string_view(argv[i]) == "display")
            {
                options.frameRateLimit = FrameRateLimit::Display;
                continue;
            }
            const std::optional<u64> rate = parseCount(argv[i]);
            if (!rate || *rate < RenderSettings::kMinFrameRate || *rate > RenderSettings::kMaxFrameRate)
            {
                std::fprintf(
                    stderr,
                    "kay-sandbox: invalid frame limit '%s': give 'display' or a number from %u to %u\n",
                    argv[i], static_cast<unsigned>(RenderSettings::kMinFrameRate),
                    static_cast<unsigned>(RenderSettings::kMaxFrameRate));
                return std::nullopt;
            }
            options.frameRateLimit = FrameRateLimit::Custom;
            options.customFrameRate = static_cast<u32>(*rate);
            continue;
        }
        if (argument == "--resolution")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --resolution needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            const std::optional<u64> percent = parseCount(argv[i]);
            if (!percent || *percent < kMinResolutionPercent || *percent > kMaxResolutionPercent)
            {
                std::fprintf(stderr, "kay-sandbox: invalid resolution '%s': give a percent from %u to %u\n",
                             argv[i], static_cast<unsigned>(kMinResolutionPercent),
                             static_cast<unsigned>(kMaxResolutionPercent));
                return std::nullopt;
            }
            options.resolutionPercent = *percent;
            continue;
        }
        if (argument == "--lights")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --lights needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            const std::optional<u64> count = parseCount(argv[i]);
            if (!count || *count < 1 || *count > kMaxCircleLights)
            {
                std::fprintf(stderr,
                             "kay-sandbox: invalid number of lights '%s': give a number from 1 to %u\n",
                             argv[i], static_cast<unsigned>(kMaxCircleLights));
                return std::nullopt;
            }
            options.circleLights = static_cast<u32>(*count);
            continue;
        }
        if (argument == "--window")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --window needs a size\n", stderr);
                return std::nullopt;
            }
            ++i;
            const std::string_view size = argv[i];
            const usize separator = size.find('x');
            const std::optional<u64> width =
                separator == std::string_view::npos ? std::nullopt : parseCount(size.substr(0, separator));
            const std::optional<u64> height =
                separator == std::string_view::npos ? std::nullopt : parseCount(size.substr(separator + 1));
            if (!width || !height || *width < kMinWindowSide || *width > kMaxWindowSide ||
                *height < kMinWindowSide || *height > kMaxWindowSide)
            {
                std::fprintf(stderr,
                             "kay-sandbox: invalid window size '%s': give WIDTHxHEIGHT, each side from %u to "
                             "%u\n",
                             argv[i], static_cast<unsigned>(kMinWindowSide),
                             static_cast<unsigned>(kMaxWindowSide));
                return std::nullopt;
            }
            options.windowWidth = static_cast<u32>(*width);
            options.windowHeight = static_cast<u32>(*height);
            continue;
        }
        if (argument == "--scene" || argument == "--level" || argument == "--capture" ||
            argument == "--camera-path" || argument == "--record-path" || argument == "--csv")
        {
            if (i + 1 >= argc || argv[i + 1][0] == '\0')
            {
                std::fprintf(stderr, "kay-sandbox: %s needs a file\n", argv[i]);
                return std::nullopt;
            }
            ++i;
            if (argument == "--scene")
            {
                options.scene = argv[i];
            }
            else if (argument == "--level")
            {
                options.level = argv[i];
            }
            else if (argument == "--capture")
            {
                options.capturePath = argv[i];
            }
            else if (argument == "--camera-path")
            {
                options.cameraPath = argv[i];
            }
            else if (argument == "--record-path")
            {
                options.recordPath = argv[i];
            }
            else
            {
                options.csvPath = argv[i];
            }
            continue;
        }
        if (argument == "--content")
        {
            const std::string_view value = i + 1 < argc ? argv[++i] : "";
            if (value != "package" && value != "cooked" && value != "source")
            {
                std::fputs("kay-sandbox: --content needs 'package', 'cooked' or 'source'\n", stderr);
                return std::nullopt;
            }
            options.content = value == "package"  ? ContentFrom::Package
                              : value == "cooked" ? ContentFrom::Cooked
                                                  : ContentFrom::Source;
            continue;
        }
        if (argument == "--loading")
        {
            const std::string_view value = i + 1 < argc ? argv[++i] : "";
            if (value != "stream" && value != "wait")
            {
                std::fputs("kay-sandbox: --loading needs 'stream' or 'wait'\n", stderr);
                return std::nullopt;
            }
            options.streamScene = value == "stream";
            continue;
        }
        if (argument == "--dynamic-resolution")
        {
            const std::string_view value = i + 1 < argc ? argv[++i] : "";
            if (value != "on" && value != "off")
            {
                std::fputs("kay-sandbox: --dynamic-resolution needs 'on' or 'off'\n", stderr);
                return std::nullopt;
            }
            options.dynamicResolution = value == "on";
            continue;
        }
        if (argument == "--watch")
        {
            const std::string_view value = i + 1 < argc ? argv[++i] : "";
            if (value != "on" && value != "off")
            {
                std::fputs("kay-sandbox: --watch needs 'on' or 'off'\n", stderr);
                return std::nullopt;
            }
            options.watchContent = value == "on";
            continue;
        }
        if (argument == "--view")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --view needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            const std::optional<GBufferView> view = kay::render::gbufferViewFromString(argv[i]);
            if (!view)
            {
                std::fprintf(
                    stderr,
                    "kay-sandbox: invalid view '%s': give final, albedo, map-occlusion, ambient-occlusion, "
                    "normal, roughness, metallic, depth, shadow-map, velocity, msaa-edges, "
                    "light-count, lightmap-uv or lightmap\n",
                    argv[i]);
                return std::nullopt;
            }
            options.view = *view;
            continue;
        }
        if (argument == "--ambient-occlusion")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --ambient-occlusion needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            std::string_view level = argv[i];
            if (level == "off")
            {
                options.ambientOcclusion = false;
                continue;
            }
            constexpr std::string_view kHalf = "-half";
            const bool half = level.ends_with(kHalf);
            if (half)
            {
                level.remove_suffix(kHalf.size());
            }
            const std::optional<AmbientOcclusionQuality> quality =
                kay::render::ambientOcclusionQualityFromString(level);
            if (!quality)
            {
                std::fprintf(stderr,
                             "kay-sandbox: invalid ambient occlusion '%s': give off, low, medium, high or "
                             "ultra, with -half after it for half resolution\n",
                             argv[i]);
                return std::nullopt;
            }
            options.ambientOcclusion = true;
            options.ambientOcclusionQuality = *quality;
            options.ambientOcclusionHalf = half;
            continue;
        }
        if (argument == "--exposure")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --exposure needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            if (std::string_view(argv[i]) == "auto")
            {
                options.exposureMode = ExposureMode::Automatic;
                continue;
            }
            if (std::string_view(argv[i]) == "camera")
            {
                options.exposureMode = ExposureMode::Camera;
                continue;
            }
            const std::optional<f32> ev100 = parseNumber(argv[i]);
            if (!ev100 || *ev100 < ExposureSettings::kMinEv100 || *ev100 > ExposureSettings::kMaxEv100)
            {
                std::fprintf(stderr,
                             "kay-sandbox: invalid exposure '%s': give auto, camera or an exposure value "
                             "from %g to %g\n",
                             argv[i], static_cast<f64>(ExposureSettings::kMinEv100),
                             static_cast<f64>(ExposureSettings::kMaxEv100));
                return std::nullopt;
            }
            options.exposureMode = ExposureMode::Manual;
            options.ev100 = *ev100;
            continue;
        }
        if (argument == "--tonemapper")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --tonemapper needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            const std::optional<Tonemapper> tonemapper = kay::render::tonemapperFromString(argv[i]);
            if (!tonemapper)
            {
                std::fprintf(stderr, "kay-sandbox: invalid tonemapper '%s': give pbr-neutral, aces or none\n",
                             argv[i]);
                return std::nullopt;
            }
            options.tonemapper = *tonemapper;
            continue;
        }
        if (argument == "--aa")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --aa needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            const std::string_view value = argv[i];
            if (value == "msaa2" || value == "msaa4" || value == "msaa8")
            {
                options.antiAliasing = AntiAliasing::Msaa;
                options.msaaSamples = static_cast<u32>(value.back() - '0');
                continue;
            }
            const std::optional<AntiAliasing> antiAliasing = kay::render::antiAliasingFromString(value);
            if (!antiAliasing)
            {
                std::fprintf(stderr,
                             "kay-sandbox: invalid antialiasing '%s': give taa, msaa, msaa2, msaa4, msaa8, "
                             "fxaa, smaa, fsr3, sgsr2 or none\n",
                             argv[i]);
                return std::nullopt;
            }
            options.antiAliasing = *antiAliasing;
            if (*antiAliasing == AntiAliasing::Msaa)
            {
                options.msaaSamples = MsaaSettings::kDefaultSamples;
            }
            continue;
        }
        if (argument == "--set")
        {
            const std::string_view assignment = i + 1 < argc ? argv[i + 1] : "";
            const usize equals = assignment.find('=');
            if (equals == std::string_view::npos || equals == 0)
            {
                std::fputs("kay-sandbox: --set needs NAME=VALUE, such as r.vsync=off\n", stderr);
                return std::nullopt;
            }
            ++i;
            options.variables.emplace_back(assignment.substr(0, equals), assignment.substr(equals + 1));
            continue;
        }
        if (argument == "--copies")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --copies needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            const std::optional<u64> copies = parseCount(argv[i]);
            if (!copies || *copies < 1 || *copies > kay::sandbox::kMaxCopiedNodes)
            {
                std::fprintf(stderr,
                             "kay-sandbox: invalid number of copies '%s': give a number from 1 to %u\n",
                             argv[i], static_cast<unsigned>(kay::sandbox::kMaxCopiedNodes));
                return std::nullopt;
            }
            options.copies = static_cast<u32>(*copies);
            continue;
        }
        if (argument == "--threads")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --threads needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            const std::optional<u64> threads = parseCount(argv[i]);
            if (!threads || *threads < 1 || *threads > kMaxThreads)
            {
                std::fprintf(stderr,
                             "kay-sandbox: invalid number of threads '%s': give a number from 1 to %u\n",
                             argv[i], static_cast<unsigned>(kMaxThreads));
                return std::nullopt;
            }
            options.threads = static_cast<u32>(*threads);
            continue;
        }
        if (argument == "--frames")
        {
            if (i + 1 >= argc)
            {
                std::fputs("kay-sandbox: --frames needs a value\n", stderr);
                return std::nullopt;
            }
            ++i;
            const std::optional<u64> frames = parseCount(argv[i]);
            if (!frames)
            {
                std::fprintf(stderr, "kay-sandbox: invalid frame count '%s'\n", argv[i]);
                return std::nullopt;
            }
            options.frameLimit = *frames;
            continue;
        }
        std::fprintf(stderr, "kay-sandbox: unknown option '%s'\n", argv[i]);
        return std::nullopt;
    }
    if (!options.level.empty() && (!options.scene.empty() || options.copies > 1))
    {
        std::fputs("kay-sandbox: --level does not go with --scene and --copies\n", stderr);
        return std::nullopt;
    }
    if (!options.cameraPath.empty() && (options.cameraMove || options.player || !options.recordPath.empty()))
    {
        std::fputs("kay-sandbox: --camera-path does not go with --camera-move, --player and --record-path\n",
                   stderr);
        return std::nullopt;
    }
    if (!options.csvPath.empty() && options.cameraPath.empty() &&
        options.frameLimit == std::numeric_limits<u64>::max())
    {
        std::fputs("kay-sandbox: --csv needs --frames or --camera-path\n", stderr);
        return std::nullopt;
    }
    return options;
}

// --capture: writes `texture`, an image of `size` pixels in render::kCaptureFormat, to `path` as a binary
// PPM; alpha is dropped. False (logged) when it cannot be read or written.
[[nodiscard]] bool writeCapture(Device& device, kay::rhi::TextureHandle texture, Extent2D size,
                                const std::filesystem::path& path)
{
    // The bytes are those of the screen already, in the order of a PPM.
    static_assert(kay::render::kCaptureFormat == kay::rhi::Format::Rgba8Srgb);
    constexpr usize kSourceBytesPerPixel = 4;
    const std::optional<std::vector<std::byte>> pixels = device.readTexture(texture, 0);
    if (!pixels)
    {
        return false; // readTexture has logged why
    }
    const usize pixelCount = usize{size.width} * size.height;
    if (pixels->size() != pixelCount * kSourceBytesPerPixel)
    {
        kay::logError("Cannot capture the frame: {} bytes read back for {}x{} pixels", pixels->size(),
                      size.width, size.height);
        return false;
    }
    const std::string header = std::format("P6\n{} {}\n255\n", size.width, size.height);
    std::vector<std::byte> file(header.size() + pixelCount * 3);
    std::memcpy(file.data(), header.data(), header.size());
    for (usize pixel = 0; pixel < pixelCount; ++pixel)
    {
        std::memcpy(file.data() + header.size() + pixel * 3, pixels->data() + pixel * kSourceBytesPerPixel,
                    3);
    }
    if (!kay::writeBinaryFile(path, file))
    {
        return false; // writeBinaryFile has logged why
    }
    kay::logInfo("Captured the last frame ({}x{}) into {}", size.width, size.height, kay::toUtf8String(path));
    return true;
}

// F5: rebuilds the shaders with the CMake and the build folder that built the sandbox, while the frames go
// on, then reloads the pipelines whose SPIR-V has changed (Device::reloadShaders), so the next frame draws
// with the new shaders. Only for development: where the build folder does not exist, F5 says so and does
// nothing else.
class ShaderReloader
{
public:
    // Starts the build (cmake --build <build folder> --target kay-shaders); nothing happens while one runs.
    void start()
    {
        if (m_build)
        {
            return;
        }
        std::error_code error;
        if (!std::filesystem::is_directory(KAY_BUILD_DIR, error))
        {
            m_status = "No build folder: F5 works only where the sandbox was built";
            kay::logWarn("Cannot rebuild the shaders: the build folder {} does not exist", KAY_BUILD_DIR);
            return;
        }
        const std::array<std::string, 5> arguments = {KAY_CMAKE_COMMAND, "--build", KAY_BUILD_DIR, "--target",
                                                      "kay-shaders"};
        m_build = Process::start(arguments);
        if (!m_build)
        {
            m_status = "Cannot run CMake: see the log";
            return;
        }
        kay::logInfo("Rebuilding the shaders");
        m_stopwatch.reset();
        m_errors.clear();
    }

    // Once per iteration, outside beginFrame and endFrame. When the build has ended, reloads the pipelines;
    // when it has failed, keeps the compiler's output for the panel, and the pipelines keep their shaders.
    void update(Device& device)
    {
        if (!m_build || !m_build->poll())
        {
            return;
        }
        const f64 seconds = m_stopwatch.elapsedSeconds();
        const int exitCode = m_build->exitCode();
        std::string output = m_build->output();
        m_build.reset();
        if (exitCode != 0)
        {
            kay::logError("The shader build failed (exit code {}) after {:.1f} s:\n{}", exitCode, seconds,
                          output);
            m_status = std::format("Build failed (exit code {}): the pipelines keep their shaders", exitCode);
            m_errors = std::move(output);
            return;
        }
        kay::logDebug("Shader build output:\n{}", output);
        const kay::rhi::ShaderReloadResult result = device.reloadShaders();
        m_status = std::format("Built in {:.1f} s: {} of {} pipelines reloaded", seconds, result.reloaded,
                               result.checked);
        if (result.failed > 0)
        {
            m_status += std::format(", {} kept their shader (see the log)", result.failed);
        }
        kay::logInfo("Shaders rebuilt in {:.1f} s: {} of {} pipelines reloaded, {} kept their shader",
                     seconds, result.reloaded, result.checked, result.failed);
    }

    // A section of the debug panel, inside its window: a button that does what F5 does, the state of the
    // last build and, after a failure, the compiler's output.
    void drawPanelSection()
    {
        if (!ImGui::CollapsingHeader("Shaders", ImGuiTreeNodeFlags_DefaultOpen))
        {
            return;
        }
        if (m_build)
        {
            ImGui::Text("Rebuilding the shaders... %.1f s", m_stopwatch.elapsedSeconds());
            return;
        }
        if (ImGui::Button("Rebuild (F5)"))
        {
            start();
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(m_status.data(), m_status.data() + m_status.size());
        if (!m_errors.empty())
        {
            ImGui::BeginChild("Shader build output", ImVec2(0.0f, kShaderErrorsHeight),
                              ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
            ImGui::TextUnformatted(m_errors.data(), m_errors.data() + m_errors.size());
            ImGui::EndChild();
        }
    }

private:
    std::optional<Process> m_build; // the running build
    kay::Stopwatch m_stopwatch;     // since the build started
    std::string m_status = "Not rebuilt yet";
    std::string m_errors; // output of the last build, when it failed
};

// The settings that have an option of their own, where it is given.
void applyOptions(const Options& options, RenderSettings& settings)
{
    const auto apply = [](const auto& option, auto& setting)
    {
        if (option)
        {
            setting = *option;
        }
    };
    apply(options.vsync, settings.vsync);
    apply(options.frameRateLimit, settings.frameRateLimit);
    apply(options.customFrameRate, settings.customFrameRate);
    if (options.resolutionPercent)
    {
        settings.resolutionScale = static_cast<f32>(*options.resolutionPercent) / 100.0f;
    }
    // A program that ends by itself measures, or takes a capture: its images are always the same.
    if (options.dynamicResolution || options.resolutionPercent ||
        options.frameLimit != std::numeric_limits<u64>::max())
    {
        settings.dynamicResolution.enabled = options.dynamicResolution.value_or(false);
    }
    apply(options.view, settings.gbufferView);
    apply(options.exposureMode, settings.exposure.mode);
    apply(options.ev100, settings.exposure.ev100);
    apply(options.tonemapper, settings.tonemapper);
    apply(options.antiAliasing, settings.antiAliasing);
    apply(options.msaaSamples, settings.msaa.samples);
    apply(options.frustumCulling, settings.frustumCulling);
    if (options.ambientOcclusion)
    {
        settings.setPassEnabled(AmbientOcclusionPass::kName, *options.ambientOcclusion);
    }
    apply(options.ambientOcclusionQuality, settings.ambientOcclusion.quality);
    apply(options.ambientOcclusionHalf, settings.ambientOcclusion.halfResolution);
    apply(options.shadowResolution, settings.shadow.resolution);
    apply(options.shadowFilter, settings.shadow.filter);
}

// The camera as --camera takes it.
[[nodiscard]] std::string cameraArgument(const Camera& camera)
{
    return std::format("{:.2f},{:.2f},{:.2f},{:.1f},{:.1f}", camera.position.x, camera.position.y,
                       camera.position.z, kay::math::degrees(camera.yaw), kay::math::degrees(camera.pitch));
}

// "KayEngine Sandbox | 144 fps (4700 possible) | CPU 0.21 ms | GPU 0.05 ms | camera 1.6 1.3 2.4"
[[nodiscard]] std::string windowTitle(const FrameFigures& figures, const Vec3& cameraPosition)
{
    std::string title = std::format("KayEngine Sandbox | {:.0f} fps", figures.framesPerSecond);
    if (figures.timedFrames > 0)
    {
        title += std::format(" ({:.0f} possible) | CPU {:.2f} ms", figures.possibleFramesPerSecond,
                             figures.cpuMilliseconds);
        title += figures.hasGpuTime ? std::format(" | GPU {:.2f} ms", figures.gpuMilliseconds)
                                    : std::string(" | GPU n/a");
    }
    title +=
        std::format(" | camera {:.1f} {:.1f} {:.1f}", cameraPosition.x, cameraPosition.y, cameraPosition.z);
    return title;
}

// `cameraPath` is that of --camera-path, read from its file.
[[nodiscard]] int runSandbox(const Options& options, const std::optional<CameraPath>& cameraPath)
{
    const kay::Stopwatch startStopwatch;
    PlatformDesc platformDesc;
    platformDesc.appName = "KayEngine Sandbox";
    platformDesc.appIdentifier = "kayengine.sandbox";
    // The log goes to a file in the user data folder too, opened first so that it gets every line. The file
    // of the previous run stays beside it as kay-sandbox.log.old: whoever tries the sandbox on another
    // machine can send both.
    const std::optional<std::filesystem::path> userData = Platform::userDataPath(platformDesc);
    std::optional<kay::LogFile> logFile;
    if (userData)
    {
        logFile = kay::LogFile::open(*userData / "kay-sandbox.log");
    }
    // A crash leaves its call stack at the end of that file. Without it the sandbox runs all the same.
    const std::optional<kay::CrashHandler> crashHandler =
        kay::CrashHandler::install(logFile ? logFile->path() : std::filesystem::path{});
    // The last lines, for the console.
    const std::optional<kay::LogHistory> logHistory = kay::LogHistory::create();
    if (!logHistory)
    {
        return 1; // LogHistory::create has already logged why
    }
    kay::logInfo("KayEngine {} sandbox, commit {}", kay::versionString(), kay::buildCommit());
    if (logFile)
    {
        kay::logInfo("Log file: {}", kay::toUtf8String(logFile->path()));
    }

    // The files of the sandbox under logical paths: user:/ here, content:/ once SDL says where it is.
    FileSystem files;
    const bool userMounted = userData && files.mount("user", *userData, MountAccess::ReadWrite);
    // Whether what the user changes is read from the runs before, and written for those after.
    const bool rememberSettings = userMounted && options.rememberSettings.value_or(
                                                     options.frameLimit == std::numeric_limits<u64>::max());

    // Before SDL starts: until then Ctrl+C and SIGTERM end the program, later they become events that nobody
    // would read here.
    if (options.waitForProfiler)
    {
        kay::logInfo("Waiting for a profiler to connect: Ctrl+C gives up");
        while (!KAY_PROFILE_CONNECTED())
        {
            std::this_thread::sleep_for(kProfilerPollInterval);
        }
        kay::logInfo("Profiler connected");
    }

    std::optional<Platform> platform = Platform::create(platformDesc);
    if (!platform)
    {
        return 1; // Platform::create has already logged why
    }
    const std::filesystem::path packagePath = platform->basePath() / "content.kpak";
    std::error_code packageError;
    const bool usePackage =
        options.content == ContentFrom::Package && std::filesystem::exists(packagePath, packageError);
    if (options.content == ContentFrom::Package && !usePackage)
    {
        kay::logWarn("There is no package '{}': the content is read from its folder",
                     kay::toUtf8String(packagePath));
    }
    if (!(usePackage ? files.mountPackage("content", packagePath)
                     : files.mount("content", platform->basePath() / "content")))
    {
        return 1; // already logged why
    }
    kay::logInfo("Content: {}", options.content == ContentFrom::Source ? "the sources"
                                : usePackage                           ? "the package content.kpak"
                                                                       : "the folder of the cooked files");
    // The settings, which the debug panel changes, and their variables, which the console and --set change by
    // name. The defaults of the variables are those of the engine, of the scene and of the quality preset:
    // the file of the user and the options come after. Before the window, so that a mistake in --set shows at
    // once.
    RenderSettings settings;
    Renderer::declarePasses(settings);
    // The scenes that the program makes leave much of the image to the dark background, which would set the
    // automatic exposure.
    const bool sceneFile = !options.level.empty() || kay::sandbox::namesSceneFile(options.scene);
    settings.exposure.mode = sceneFile ? ExposureMode::Automatic : ExposureMode::Camera;
    settings.emissiveScale = sceneFile ? kSceneEmissiveScale : 1.0f;
    kay::JobSystemDesc jobSystemDesc;
    bool gpuMarkers = true;
    kay::game::TimeControl gameTime;
    PlayerInput playerInput(files, rememberSettings);
    kay::CVarRegistry variables;
    kay::render::registerCVars(variables, settings);
    variables.addInt({"jobs.maxThreads", "The most threads of the job system, read at the start only",
                      kay::CVarFlags::Saved},
                     jobSystemDesc.maxThreads, 1, static_cast<u32>(kMaxThreads));
    variables.addBool({"rhi.gpuMarkers", "Notes which pass the GPU is in, for the log of a lost device; read "
                                         "at the start only"},
                      gpuMarkers);
    bool portalCulling = true;
    variables.addBool({"scene.portalCulling", "Leaves out the cells of a level that no portal shows",
                       kay::CVarFlags::Development},
                      portalCulling);
    kay::game::registerCVars(variables, gameTime);
    kay::game::CharacterSettings characterSettings;
    kay::game::registerCVars(variables, characterSettings);
    playerInput.registerCVars(variables);
    GameAudio audio;
    audio.registerCVars(variables);
    Multiplayer multiplayer;
    multiplayer.registerCVars(variables);
    // The variables that the user changed in the runs before; the options come after, for this run only.
    SettingsFile settingsFile(files, variables, {"user:/settings.json", kSettingsVersion, {}});
    // The quality preset gives the variables their defaults, so it comes first: the one of the runs before,
    // or of --preset. A program that ends by itself measures, or takes a capture: it has the defaults of the
    // engine, the same on every GPU, unless it is told otherwise.
    kay::game::QualityControlDesc qualityDesc;
    if (!rememberSettings || options.quality || options.measureGpu)
    {
        qualityDesc.choice.clear();
    }
    kay::game::QualityControl quality(files, variables, qualityDesc);
    const bool usePresets = options.quality || options.automaticQuality || options.measureGpu ||
                            options.frameLimit == std::numeric_limits<u64>::max();
    if (usePresets && !quality.load())
    {
        return 1; // already logged why
    }
    if (options.quality)
    {
        quality.use(*options.quality);
    }
    std::optional<SceneSetup> setup;
    const auto applySettings = [&]
    {
        quality.apply();
        if (rememberSettings)
        {
            settingsFile.load();
        }
        applyOptions(options, settings);
        portalCulling = options.frustumCulling.value_or(portalCulling);
        for (const auto& [name, value] : options.variables)
        {
            const kay::CVarReply reply = variables.setFromText(name, value);
            if (!reply.succeeded)
            {
                kay::logError("--set {}={}: {}", name, value, reply.text);
                return false;
            }
            kay::logInfo("--set: {}", reply.text);
        }
        if (setup && setup->level)
        {
            kay::scene::applySettings(*setup->level, variables);
        }
        settingsFile.ignoreChanges();
        return true;
    };
    if (!applySettings())
    {
        return 1;
    }
    jobSystemDesc.threadCount = options.threads;

    if (!playerInput.load())
    {
        return 1; // already logged why
    }

    // Read before the window opens, like the scene, so that a broken build or a missing scene does not flash
    // an empty window on screen. The Renderer reads the shaders of its passes from the same folder. The
    // pipelines remember the paths, so that F5 can reload them.
    const std::filesystem::path shaderFolder = platform->basePath() / "shaders";
    const std::filesystem::path imguiShaderPath = shaderFolder / "imgui.spv";
    const std::optional<std::vector<std::byte>> imguiShader = kay::readBinaryFile(imguiShaderPath);
    if (!imguiShader)
    {
        return 1; // readBinaryFile has already logged why
    }
    // The job system, for the work that can run on all the cores: the images of a scene, and the draws of the
    // passes that have many.
    std::optional<kay::JobSystem> jobs = kay::JobSystem::create(jobSystemDesc);
    if (!jobs)
    {
        return 1; // JobSystem::create has already logged why
    }
    kay::logInfo("Job system: {} threads", jobs->threadCount());
    const bool heard = options.audio.value_or(options.frameLimit == std::numeric_limits<u64>::max());
    if (!audio.start(files, &*jobs, !heard, options.sound))
    {
        return 1; // already logged why
    }
    // What the sandbox draws, in CPU memory until the GPU and the scene have their copies.
    kay::sandbox::SceneFolders sceneFolders;
    sceneFolders.content = platform->basePath() / "content";
    sceneFolders.source = KAY_CONTENT_DIR;
    sceneFolders.cooked = options.content != ContentFrom::Source ? &files : nullptr;
    sceneFolders.stream = options.streamScene.value_or(options.frameLimit == std::numeric_limits<u64>::max());
    setup = options.level.empty()
                ? kay::sandbox::setUpScene(options.scene, sceneFolders, &*jobs, options.copies,
                                           settings.textureMaxSize)
                : kay::sandbox::setUpLevel(options.level, sceneFolders, &*jobs, settings.textureMaxSize);
    if (!setup)
    {
        return 1; // both have already logged why
    }
    const u64 sharedSceneHash = kay::sandbox::sceneHash(*setup); // before anything is added to it
    if (setup->level)
    {
        kay::scene::applySettings(*setup->level, variables);
    }
    // What Jolt keeps for the whole process, before the first shape and until after the last body.
    const kay::physics::PhysicsLibrary physicsLibrary;
    const kay::Stopwatch shapesStopwatch;
    std::vector<kay::physics::MeshShapes> collisionShapes =
        kay::sandbox::collisionShapes(*setup, files, *jobs);
    const f64 shapesMilliseconds = shapesStopwatch.elapsedMilliseconds();

    constexpr std::string_view kEmissiveScale = "r.emissiveScale";
    if (setup->fromFile && kay::sandbox::givesLuminances(setup->asset) &&
        std::ranges::none_of(options.variables,
                             [&](const auto& variable) { return variable.first == kEmissiveScale; }))
    {
        settings.emissiveScale = 1.0f;
    }

    WindowDesc windowDesc;
    windowDesc.title = "KayEngine Sandbox";
    windowDesc.width = options.windowWidth;
    windowDesc.height = options.windowHeight;
    std::optional<Window> window = Window::create(*platform, windowDesc);
    if (!window)
    {
        return 1; // Window::create has already logged why
    }

    // Declared after the window, so it is destroyed first: the Vulkan surface must go before the window does.
    // Vsync, anisotropy and the frame-rate limit go to the device again at every iteration.
    DeviceDesc deviceDesc;
    deviceDesc.applicationName = "KayEngine Sandbox";
    deviceDesc.window = &*window;
    deviceDesc.vsync = settings.vsync;
    deviceDesc.lowLatency = settings.lowLatency;
    deviceDesc.gpuMarkers = gpuMarkers;
    deviceDesc.anisotropy = settings.anisotropy;
    deviceDesc.frameRateLimit = settings.frameRateLimitFor(window->displayRefreshRate());
    if (userData)
    {
        deviceDesc.pipelineCachePath = *userData / "pipeline-cache.bin";
    }
    std::optional<Device> device = Device::create(deviceDesc);
    if (!device)
    {
        return 1; // Device::create has already logged why
    }
    // The asset on the GPU: the number of its first mesh goes to the scene below. The Renderer draws it.
    // Both are declared after the device, so they go first.
    GpuAssets gpuAssets(*device);
    // The light that kay-bake has computed for the level, when it has.
    kay::game::LevelLight levelLight(*device);
    const std::optional<kay::Guid> levelGuid = setup->cooked ? setup->cooked->levelGuid : std::nullopt;
    std::optional<u32> firstMesh;
    // Keeps on the GPU the levels of the textures that the image needs, for a scene that comes a piece at a
    // time.
    std::optional<kay::game::TextureStreamer> textures;
    // Brings the meshes and the images of a cooked scene while the frames go on.
    std::optional<SceneLoader> sceneLoader;
    if (setup->toLoad)
    {
        sceneLoader.emplace(files, *jobs, gpuAssets);
        textures.emplace(*device, files, *jobs, gpuAssets);
        firstMesh = sceneLoader->start(kay::sandbox::kCookedPath, setup->cooked->parts,
                                       settings.textureMaxSize, &*textures);
        if (levelGuid)
        {
            sceneLoader->startLight(kay::sandbox::kCookedPath, *levelGuid, levelLight);
        }
    }
    else
    {
        const kay::Stopwatch uploadStopwatch;
        firstMesh = gpuAssets.addAsset(setup->asset);
        device->flushUploads();
        if (levelGuid)
        {
            levelLight.load(files, kay::sandbox::kCookedPath, *levelGuid);
        }
        if (firstMesh && setup->fromFile)
        {
            kay::logInfo(
                "Scene on the GPU in {:.0f} ms: {} meshes, {} materials, {} textures, from {:.1f} MiB of "
                "system memory",
                uploadStopwatch.elapsedMilliseconds(), gpuAssets.meshCount(), gpuAssets.materialCount(),
                gpuAssets.textureCount(),
                static_cast<f64>(kay::assets::systemMemoryBytes(setup->asset)) / kBytesPerMiB);
        }
    }
    // Loads the images again when the largest size of the textures changes and, where the sources and
    // kay-cook are, what somebody saves.
    std::optional<ContentReloader> contentReloader;
    if (firstMesh && *firstMesh < gpuAssets.meshCount() && setup->cooked)
    {
        contentReloader.emplace(files, *jobs, gpuAssets);
        contentReloader->start(kay::sandbox::kCookedPath, std::move(*setup->cooked),
                               gpuAssets.assetOf(*firstMesh), settings.textureMaxSize);
        if (textures)
        {
            contentReloader->followTextures(*textures);
        }
        if (levelGuid)
        {
            contentReloader->followLight(levelLight);
        }
        // Not from the package, which kay-cook would write whole every time.
        std::error_code error;
        const std::filesystem::path sources = KAY_CONTENT_DIR;
        const bool canWatch = !usePackage && std::filesystem::exists(sources, error) &&
                              std::filesystem::exists(KAY_COOK_COMMAND, error);
        if (canWatch && options.watchContent.value_or(options.frameLimit == std::numeric_limits<u64>::max()))
        {
            contentReloader->watch({sources, sources / kay::assets::kCookedFolder, KAY_COOK_COMMAND});
        }
    }
    if (options.watchContent.value_or(false) && !(contentReloader && contentReloader->isWatching()))
    {
        kay::logWarn("--watch on: nothing is watched. It needs --content cooked, something to draw that "
                     "kay-cook has made, and the folder where the sandbox was built");
    }
    // The preset for this GPU, when nobody has chosen one. The measure starts once the scene is there.
    bool chooseQuality = usePresets && !options.quality;
    if (chooseQuality && !options.measureGpu)
    {
        const std::optional<Quality> before = quality.quality();
        chooseQuality = !quality.chooseFor(device->gpuInfo());
        if (!chooseQuality && quality.quality() != before && !applySettings())
        {
            return 1;
        }
    }
    // The body of who walks, for the third person.
    const std::optional<u32> playerMesh = gpuAssets.addAsset(kay::sandbox::makePlayerAsset());
    // With --capture, every frame is drawn a second time into an image that can be read back; the one of the
    // last frame is written at exit.
    const bool capturing = !options.capturePath.empty();
    kay::render::RendererDesc rendererDesc;
    rendererDesc.shaderFolder = shaderFolder;
    rendererDesc.outputFormat = device->backbufferFormat();
    rendererDesc.capture = capturing;
    std::optional<Renderer> renderer = Renderer::create(*device, rendererDesc);
    if (!firstMesh || !playerMesh || !renderer)
    {
        return 1; // the device or the Renderer has already logged why
    }
    // The frame's passes, rebuilt every frame, and their temporary textures (the G-buffer), kept between
    // frames. The pool is declared after the device, so it goes first.
    RenderGraph graph;
    TexturePool texturePool(*device);
    // The debug interface, drawn over the cube into the backbuffer. Its windows keep their place between runs
    // in the user data folder. Declared after the device, so it goes first.
    kay::render::ImGuiRendererDesc imguiDesc;
    imguiDesc.shader = *imguiShader;
    imguiDesc.shaderPath = imguiShaderPath;
    imguiDesc.targetFormat = device->backbufferFormat();
    if (userData)
    {
        imguiDesc.settingsPath = *userData / "imgui.ini";
    }
    std::optional<ImGuiRenderer> imgui = ImGuiRenderer::create(*device, imguiDesc);
    if (!imgui)
    {
        return 1; // the device has already logged why
    }
    // F1 hides the interface: no ImGui frame and no "ImGui" pass, whose cost goes away with it. The debug
    // panel keeps measuring meanwhile, for the title.
    DebugPanel panel;
    bool interfaceShown = options.interfaceShown;
    // F2 opens it: the last lines of the log, and a line that changes the variables.
    Console console(variables, *logHistory);
    // F5 and the panel's button start a shader build; one still running when the sandbox closes is stopped.
    ShaderReloader shaderReloader;

    // The scene: an entity for each node of the asset, one for each light, and the camera. Every frame, what
    // render draws is copied out of the scene into renderView (kay/game/SceneView.h), whose lists keep
    // their memory. Before it the world of the physics, which must outlive the bodies of its entities.
    kay::physics::PhysicsWorld physicsWorld(*jobs, kay::sandbox::physicsWorldFor(*setup));
    kay::scene::Scene scene;
    kay::scene::AssetPlacement placement;
    placement.firstMesh = *firstMesh;
    if (options.circleLights > 0)
    {
        for (kay::assets::Node& node : setup->asset.nodes) // those of a level are there
        {
            node.light = kay::assets::kNoIndex;
        }
    }
    const std::vector<kay::scene::Entity> nodeEntities = scene.addAsset(setup->asset, placement);
    Camera& camera = scene.camera(); // no other joins it in the world, so the reference lasts
    camera.position = setup->start.position;
    camera.lookAt(setup->start.target);
    camera.verticalFov = setup->start.verticalFov;
    if (options.camera)
    {
        camera.position = options.camera->position;
        camera.yaw = std::remainder(kay::math::radians(options.camera->yawDegrees), 2.0f * kay::math::kPi);
        camera.pitch = kay::math::radians(options.camera->pitchDegrees);
    }
    // --lights puts its lights, where the camera starts, in place of the scene's, which then stay as they are
    // in their file.
    if (options.circleLights > 0)
    {
        kay::sandbox::addLightCircle(scene, camera.position, options.circleLights);
        setup->lightsSavePaths.clear();
        kay::logInfo("{} point lights of {:.3g} cd around the camera's starting point (--lights), in place "
                     "of the {} of the scene",
                     options.circleLights,
                     kay::sandbox::kLightCircleIntensity / static_cast<f32>(options.circleLights),
                     setup->lights.size() + setup->asset.lights.size());
    }
    else
    {
        for (const kay::import::PlacedLight& light : setup->lights)
        {
            kay::sandbox::addLight(scene, light);
        }
    }
    if (options.shadowLight && !kay::sandbox::chooseShadowLight(scene, *options.shadowLight))
    {
        kay::logError("--shadow: the scene has no spot light named '{}'", *options.shadowLight);
        return 1;
    }
    if (kay::sandbox::addFallbackLight(scene))
    {
        kay::logInfo("The scene has no lights: a directional light of {} lux shines from above",
                     kay::sandbox::kFallbackLightIlluminance);
    }
    // What moves in the scene, in fixed steps.
    GameLoop game(scene, gameTime, &physicsWorld);
    if (options.spin != 0.0f)
    {
        scene.updateTransforms();
        game.spinMeshes(options.spin);
    }
    // After --spin, which decides what moves. The bodies keep the shapes they use.
    const kay::Stopwatch bodiesStopwatch;
    const u32 movableBodies = kay::game::addMovableBodies(scene.world(), physicsWorld, setup->asset.nodes,
                                                          nodeEntities, collisionShapes);
    const u32 meshBodies =
        kay::game::addMeshBodies(scene.world(), physicsWorld, collisionShapes, placement.firstMesh);
    // What moves in the scene of the physics.
    std::optional<PhysicsPlayground> playground;
    if (setup->name == kay::sandbox::kPhysicsSceneName && !setup->fromFile)
    {
        playground.emplace(scene, physicsWorld, collisionShapes, placement.firstMesh);
        playerInput.enablePlayground(true);
    }
    // What the others see move, if they enter: all that can move now, before anybody walks.
    kay::sandbox::SharedGame sharedGame(scene, physicsWorld, game, playground ? &*playground : nullptr);
    collisionShapes = {};
    kay::logInfo(
        "Physics: {} bodies, {} of which it can move, in {:.1f} ms, their shapes in {:.1f} ms; {:.2f} "
        "MiB",
        movableBodies + meshBodies, movableBodies, bodiesStopwatch.elapsedMilliseconds(), shapesMilliseconds,
        static_cast<f64>(physicsLibrary.memoryBytes()) / kBytesPerMiB);
    // Who walks, in place of the free camera, when the key P or --player says so.
    Player player(sharedGame, scene, physicsWorld, playerInput, characterSettings, *playerMesh);
    game.setPlayer(&player);
    // What it all sounds like, and the same for the panel.
    game.setSounds(&audio.contacts());
    sharedGame.setSounds(&audio.contacts());
    kay::sandbox::GameEvents gameEvents(setup->asset.materials);
    game.setEvents(&gameEvents);
    if (const u32 sources = kay::sandbox::addSceneSounds(scene.world(), audio.player()); sources > 0)
    {
        kay::logInfo("{} objects make a sound of their own", sources);
    }
    if (options.player && !player.enter(*options.player))
    {
        kay::logError("--player: there is no place to stand under the camera");
        return 1;
    }
    // The window "Scene" changes the lights. The GPU and the scene have their copies of the rest: the one in
    // CPU memory is not needed any more.
    std::function<bool(const kay::scene::Scene&)> saveLights;
    if (setup->level && !setup->lightsSavePaths.empty())
    {
        saveLights = [lights = kay::sandbox::LevelLights(std::move(*setup->level), nodeEntities),
                      paths = std::move(setup->lightsSavePaths)](const kay::scene::Scene& lit) mutable
        {
            return lights.save(lit, paths);
        };
    }
    else if (!setup->lightsSavePaths.empty())
    {
        saveLights = [paths = std::move(setup->lightsSavePaths)](const kay::scene::Scene& lit)
        {
            return kay::sandbox::saveSceneLights(lit, paths);
        };
    }
    SceneWindow sceneWindow(std::move(saveLights));
    const std::string sceneLabel =
        std::format("{}: {}", options.level.empty() ? "Scene" : "Level", setup->name);
    Multiplayer::Desc multiplayerDesc;
    multiplayerDesc.version = std::format("KayEngine sandbox {}", kay::versionString());
    multiplayerDesc.contentHash = sharedSceneHash ^ sharedGame.hash();
    multiplayerDesc.game = &sharedGame;
    multiplayerDesc.place = setup->name;
    multiplayer.start(std::move(multiplayerDesc));
    if (options.hostPort && !multiplayer.host(*options.hostPort))
    {
        return 1; // already logged why
    }
    if (!options.join.empty() && !multiplayer.join(options.join))
    {
        return 1; // already logged why
    }
    setup.reset();
    // What the big systems hold of the memory of the process, for the panel and the log at exit. The assets
    // hold none any more.
    const auto systemMemory = [&]
    {
        return std::array{
            SystemMemoryPart{"scene", scene.systemMemoryBytes()},
            SystemMemoryPart{"render", renderer->systemMemoryBytes() + graph.systemMemoryBytes() +
                                           gpuAssets.systemMemoryBytes()},
            SystemMemoryPart{"physics", physicsLibrary.memoryBytes()},
            SystemMemoryPart{"audio", audio.memoryBytes()},
        };
    };
    kay::render::RenderView renderView;
    // projection * view of the frame before, for the velocity: none before the first frame.
    std::optional<Mat4> previousClipFromWorld;
    // The cells of the level that the camera sees, and what they leave out of the view.
    kay::scene::VisibleCells visibleCells;
    Mat4 visibleClipFromWorld(1.0f); // the view and projection they were found with
    kay::game::HiddenFromView hidden;
    // The shapes drawn over the image, chosen in the section "Debug" of the panel.
    kay::render::DebugDraw debugDraw;
    kay::sandbox::DebugShapes debugShapes = options.debugShapes;
    // The meshes of game::addProbeSpheres and of game::addReflectionSpheres, once someone has asked for them.
    std::optional<u32> probeSphere;
    std::optional<u32> mirrorSphere;
    kay::game::FlyCamera flyCamera; // with a clock of its own: it flies around a paused game too
    bool mouseHeld = false;         // by the view, which it turns: the pointer is hidden, and does not leave

    Input input;
    kay::Stopwatch clock;
    kay::Stopwatch imguiStopwatch;    // time since the previous ImGui frame
    kay::Stopwatch exposureStopwatch; // time since the previous drawn frame, for RenderView::deltaSeconds
    kay::Stopwatch frameStopwatch;
    // frameStopwatch measures the interval since the previous drawn frame, with no skipped frame in between.
    bool frameIntervalValid = false;
    kay::Stopwatch timeStopwatch; // time since the previous iteration, for the game and the camera
    u64 frameCount = 0;
    u64 drawnFrames = 0;
    bool measured = !options.measureGpu; // --measure-gpu has done its work
    u64 lastTimedFrame = 0; // FrameTimings::frameNumber of the last times taken into the statistics
    // With --frames, the times are kept for the statistics at exit.
    const bool collectStatistics = options.frameLimit != std::numeric_limits<u64>::max();
    kay::rhi::TextureHandle capturedTexture;
    Extent2D capturedSize;
    kay::sandbox::CameraRecorder recorder; // --record-path
    f64 startSeconds = 0.0;                // from the start of the program to the end of the first frame
    FrameStatistics statistics;
    if (collectStatistics)
    {
        statistics.reserve(static_cast<usize>(std::min<u64>(options.frameLimit, kMaxFrameTimes)));
    }

    while (!window->shouldClose() && frameCount < options.frameLimit)
    {
        // The frame-rate limit's wait comes before the input is read, so it does not make the input older.
        device->waitForNextFrame();
        platform->pumpEvents(*window, input);
        // F1 works even while ImGui has the keyboard, so the interface can always be hidden.
        if (input.wasKeyPressed(Key::F1))
        {
            interfaceShown = !interfaceShown;
        }
        // F2 opens and closes the console, which is part of the interface: a hidden one comes back with it.
        if (input.wasKeyPressed(Key::F2))
        {
            console.setShown(!interfaceShown || !console.isShown());
            interfaceShown = true;
        }
        // F5 too: it rebuilds the shaders while the frames go on, and the pipelines change between two
        // frames.
        if (input.wasKeyPressed(Key::F5))
        {
            shaderReloader.start();
        }
        shaderReloader.update(*device);
        // ImGui's wishes come from its previous frame: while a text field is active the keys are its, and the
        // mouse is its while the cursor is over one of its windows. A hidden interface wants nothing.
        const bool keyboardFree = !interfaceShown || !imgui->wantsKeyboard();
        if (keyboardFree && input.wasKeyPressed(Key::Escape))
        {
            window->requestClose();
        }

        if (window->consumeResized())
        {
            const Extent2D size = window->pixelSize();
            kay::logDebug("Window resized to {}x{} pixels", size.width, size.height);
        }

        // The real time since the previous iteration, drawn or not.
        const u64 frameNanoseconds = timeStopwatch.elapsedNanoseconds();
        timeStopwatch.reset();
        const u64 gameNanoseconds = capturing || cameraPath ? kay::game::kStepNanoseconds : frameNanoseconds;

        // The mouse turns the free camera when its button goes down outside ImGui's windows, and until it
        // goes up; it turns the view of who walks all the time, unless it has been freed.
        kay::game::InputAccess access;
        access.keyboard = keyboardFree;
        access.mouse =
            player.isWalking() ? !player.isMouseFree() : mouseHeld || !interfaceShown || !imgui->wantsMouse();
        playerInput.update(input, frameNanoseconds, access);
        if (playerInput.holdsMouse() != mouseHeld)
        {
            mouseHeld = !mouseHeld;
            window->setRelativeMouseMode(mouseHeld); // logs on failure; the mouse then still turns the camera
        }
        multiplayer.update(static_cast<f64>(frameNanoseconds) * 1e-9);
        player.beginFrame();
        // The game advances by whole steps, and what moves is placed between the last two.
        game.update(gameNanoseconds);
        player.endFrame(game.clock().alpha(), static_cast<f32>(static_cast<f64>(gameNanoseconds) * 1e-9));
        if (playground)
        {
            playground->update();
            if (playerInput.resetsPlayground())
            {
                sharedGame.resetPlayground();
            }
            if (playerInput.throwsBall())
            {
                kay::sandbox::throwBall(sharedGame, scene, &player);
            }
        }
        multiplayer.send(static_cast<f64>(frameNanoseconds) * 1e-9);
        if (cameraPath)
        {
            const kay::sandbox::CameraPose pose =
                cameraPath->at(static_cast<f64>(frameCount) / CameraPath::kFrameRate);
            camera.position = pose.position;
            camera.yaw = pose.yaw;
            camera.pitch = pose.pitch;
        }
        else if (!player.isWalking())
        {
            flyCamera.update(camera, playerInput.camera(), frameNanoseconds);
        }
        // --camera-move: the same step at every frame, drawn or not, as --frames counts them: a run with
        // --frames ends at the same place every time.
        if (options.cameraMove)
        {
            if (player.isWalking())
            {
                player.walkTowards(options.cameraMove->step);
            }
            else
            {
                camera.position += options.cameraMove->step;
            }
            camera.yaw = std::remainder(camera.yaw + kay::math::radians(options.cameraMove->yawDegrees),
                                        2.0f * kay::math::kPi);
        }
        if (!options.recordPath.empty())
        {
            recorder.update({camera.position, camera.yaw, camera.pitch},
                            static_cast<f64>(frameNanoseconds) * 1e-9);
        }
        audio.update(scene.world(), camera, window->hasFocus());

        // The settings changed by the panel or the console in the previous iteration: a new present mode
        // takes effect in this beginFrame, a new anisotropy waits for the GPU first, a new frame-rate limit
        // applies from the next iteration's wait. The display's refresh rate is asked every time: the window
        // can move to another display.
        kay::render::applyDeviceSettings(*device, settings, window->displayRefreshRate());
        if (chooseQuality && !(sceneLoader && !sceneLoader->isDone()))
        {
            chooseQuality = false;
            quality.startMeasure(device->gpuInfo(), options.measureGpu);
        }
        if (quality.measuring())
        {
            // The GPU goes as fast as it can, on the same image for every preset.
            settings.dynamicResolution.enabled = false;
            device->setVsync(false);
            device->setFrameRateLimit(0.0);
        }
        // beginFrame decides whether there is anything to draw into: not while the window is minimized or has
        // zero size. Calling it at every iteration also keeps the pauses out of the CPU times.
        const bool drawing = device->beginFrame(window->pixelSize());
        if (sceneLoader)
        {
            sceneLoader->update(); // with the window hidden too
        }
        if (contentReloader)
        {
            contentReloader->update(settings.textureMaxSize);
        }
        if (textures)
        {
            textures->update();
        }
        if (drawing)
        {
            // The interface of this frame, first, so that the settings it changes apply to this frame; the
            // mouse is not ImGui's while it turns the camera. The camera's position goes into the panel.
            if (interfaceShown)
            {
                KAY_PROFILE_ZONE("Interface");
                imgui->beginFrame(input, {window->size(), window->pixelSize(),
                                          static_cast<f32>(imguiStopwatch.elapsedSeconds()), !mouseHeld});
                imguiStopwatch.reset();
                panel.draw(*device, settings, renderer->exposure(), renderer->imageSize());
                if (quality.measuring())
                {
                    kay::sandbox::drawQualityMeasure();
                }
                if (ImGui::Begin(DebugPanel::kWindowName))
                {
                    ImGui::TextUnformatted(sceneLabel.c_str());
                    if (sceneLoader)
                    {
                        sceneLoader->drawPanelSection();
                    }
                    ImGui::Text("Camera %s", cameraArgument(camera).c_str());
                    // The window "Scene" tells how many have each component.
                    ImGui::Text("Entities %u", scene.world().entityCount());
                    if (const kay::scene::CellGraph& level = scene.cells(); !level.isEmpty())
                    {
                        const kay::u32 cell = level.cellAt(camera.position);
                        ImGui::Text("Cell %s of %zu",
                                    cell != kay::scene::kNoCell ? level.cells()[cell].name.c_str() : "none",
                                    level.cells().size());
                        ImGui::Checkbox("Culling through the portals", &portalCulling);
                        ImGui::SetItemTooltip("Leaves out the objects and the lights of the rooms that no "
                                              "door shows. \"Freeze its view\" holds it too.");
                        // Of the previous frame, as the lines below.
                        if (visibleCells.showsEverything())
                        {
                            ImGui::TextUnformatted("Every cell is visible");
                        }
                        else
                        {
                            ImGui::Text("Cells visible %u; hidden: %u instances, %u lights",
                                        visibleCells.count(), hidden.instances + hidden.shadowOnly,
                                        hidden.lights);
                        }
                    }
                    // Of the previous frame: the parts of the meshes drawn and those out of view, and the
                    // time to tell them apart; the draws of the transparent surfaces; the triangles; the
                    // lights of the scene, and those the pass "Lighting" used; the parts drawn into the
                    // shadow map, when a light casts it.
                    ImGui::Text("Parts %u, culled %u in %.3f ms", renderer->drawCount(),
                                renderer->culledCount(), renderer->cullingMilliseconds());
                    ImGui::Text("Transparent draws %u", renderer->transparentDrawCount());
                    ImGui::Text("Triangles %llu, %llu for the shadow",
                                static_cast<unsigned long long>(renderer->triangleCount()),
                                static_cast<unsigned long long>(renderer->shadowTriangleCount()));
                    ImGui::Text("Lights %u, shaded %u", renderer->lightCount(), renderer->shadedLightCount());
                    if (const auto clusters = renderer->lightClusters())
                    {
                        ImGui::Text("Lights in a cluster %.1f, at most %u%s",
                                    static_cast<f64>(clusters->averageLights), clusters->most,
                                    clusters->overflowed > 0 ? ": some do not fit" : "");
                    }
                    if (renderer->shadowClipFromWorld())
                    {
                        ImGui::Text("Shadow map parts %u", renderer->shadowDrawCount());
                    }
                    shaderReloader.drawPanelSection();
                    if (contentReloader)
                    {
                        contentReloader->drawPanelSection();
                    }
                    const kay::sandbox::QualityRequest wanted = kay::sandbox::drawQualitySection(quality);
                    if (wanted.quality)
                    {
                        quality.choose(*wanted.quality);
                        chooseQuality = false;
                    }
                    else if (wanted.automatic)
                    {
                        quality.forget();
                        chooseQuality = !quality.chooseFor(device->gpuInfo());
                        quality.apply();
                    }
                    kay::sandbox::drawTexturesSection(textures ? &*textures : nullptr, settings);
                    game.drawPanelSection();
                    kay::sandbox::drawPhysicsSection(scene, physicsWorld, physicsLibrary,
                                                     game.shownPhysicsMilliseconds(), &sharedGame, &player);
                    player.drawPanelSection();
                    gameEvents.drawPanelSection(scene.world());
                    audio.drawPanelSection();
                    multiplayer.drawPanelSection();
                    playerInput.drawPanelSection(input, *platform);
                    kay::sandbox::drawDebugShapesSection(debugShapes);
                }
                ImGui::End();
                sceneWindow.draw(scene);
                console.draw();
            }

            // The 3D image has the backbuffer's proportions, at the resolution of the settings: the
            // projection takes the backbuffer's aspect, so the stretched image keeps the right shape.
            const Extent2D outputSize = device->backbufferSize();
            const f32 aspect = static_cast<f32>(outputSize.width) / static_cast<f32>(outputSize.height);
            scene.updateTransforms();
            const kay::Stopwatch viewStopwatch;
            if (!portalCulling)
            {
                visibleCells.showEverything();
            }
            // The culling's "Freeze its view" holds them too, but not from a level to another.
            else if (!settings.freezeCulling || visibleCells.cellCount() != scene.cells().cells().size())
            {
                visibleClipFromWorld = camera.projectionMatrix(aspect) * camera.viewMatrix();
                visibleCells.update(scene.cells(), camera.position, visibleClipFromWorld);
            }
            hidden = kay::game::fillRenderView(scene, aspect, renderView, &visibleCells);
            if (textures)
            {
                textures->follow(scene, renderView.camera, settings.sceneExtent(outputSize).height, settings,
                                 &visibleCells);
            }
            if (settings.lightmaps && settings.lightProbes)
            {
                levelLight.lightInstances(renderView, gpuAssets);
            }
            const f64 viewMilliseconds = viewStopwatch.elapsedMilliseconds();
            renderView.camera.previousClipFromWorld = previousClipFromWorld;
            previousClipFromWorld = renderView.camera.projection * renderView.camera.view;
            renderView.deltaSeconds =
                cameraPath ? kay::game::kStepSeconds : static_cast<f32>(exposureStopwatch.elapsedSeconds());
            exposureStopwatch.reset();
            // A slow cycle through dark colors shows that frames keep coming; Space brightens it, a visible
            // check that keyboard input reaches the loop. With --capture it stands still, so that two
            // captures can be compared. In cd/m², like all the light of the frame.
            const f32 phase =
                capturing || cameraPath ? 0.0f : static_cast<f32>(clock.elapsedSeconds()) * 0.5f;
            const bool brighter = keyboardFree && !player.isWalking() && input.isKeyDown(Key::Space);
            const f32 brightness = brighter ? 3.0f : 1.0f;
            renderView.background = Vec3(brightness * (1.5f + 1.1f * (1.0f + std::sin(phase))),
                                         brightness * (1.5f + 1.1f * (1.0f + std::sin(phase + 2.1f))),
                                         brightness * (3.0f + 1.1f * (1.0f + std::sin(phase + 4.2f))));

            // The Renderer adds the frame's passes, ending in the backbuffer; the graph times each pass and
            // labels it for RenderDoc.
            graph.clear();
            const GraphTexture backbuffer = graph.importTexture(
                device->backbuffer(), kay::rhi::TextureState::ColorAttachment, "Backbuffer");
            // The shapes of the debug drawing, for this frame only. The culling compares the parts with the
            // frustum of this camera, or with the one frozen in an earlier frame.
            kay::sandbox::DebugShapesFrame debugFrame;
            debugFrame.view = &renderView;
            debugFrame.assets = &gpuAssets;
            debugFrame.scene = &scene;
            debugFrame.frozen = settings.freezeCulling && renderer->cullingClipFromWorld().has_value();
            if (settings.frustumCulling)
            {
                debugFrame.cullingClipFromWorld = debugFrame.frozen
                                                      ? *renderer->cullingClipFromWorld()
                                                      : renderView.camera.projection * renderView.camera.view;
            }
            // The shadow map of the last frame: the same light, unless it has just changed.
            debugFrame.shadowClipFromWorld = renderer->shadowClipFromWorld();
            debugFrame.visibleCells = &visibleCells;
            debugFrame.visibleClipFromWorld = visibleClipFromWorld;
            debugFrame.physics = &physicsWorld;
            kay::sandbox::addDebugShapes(debugDraw, debugShapes, debugFrame);
            // After the boxes of the parts: these are not of the scene.
            if (debugShapes.probes && !levelLight.probes().isEmpty())
            {
                if (!probeSphere)
                {
                    probeSphere = gpuAssets.addAsset(kay::game::makeProbeSphere());
                }
                if (!probeSphere)
                {
                    return 1; // the GpuAssets have already logged why
                }
                kay::game::addProbeSpheres(renderView, debugDraw, levelLight.probes(), *probeSphere);
            }
            if (debugShapes.reflections && !levelLight.reflectionProbes().isEmpty())
            {
                if (!mirrorSphere)
                {
                    mirrorSphere = gpuAssets.addAsset(kay::game::makeMirrorSphere());
                }
                if (!mirrorSphere)
                {
                    return 1; // the GpuAssets have already logged why
                }
                kay::game::addReflectionSpheres(renderView, debugDraw, levelLight.reflectionProbes(),
                                                *mirrorSphere);
            }
            if (player.reached())
            {
                kay::sandbox::addHighlight(debugDraw, scene.world(), player.reached()->entity);
            }
            const std::optional<kay::render::FrameResult> frame =
                renderer->addFrame(graph, {backbuffer, outputSize}, renderView, gpuAssets, settings,
                                   &debugDraw, levelLight.bakedLight());
            if (!frame)
            {
                return 1; // the Renderer has already logged why
            }
            if (interfaceShown)
            {
                // The names of the lights, behind the windows; with the lines, which the panel can turn off.
                if (settings.isPassEnabled(DebugDrawPass::kName))
                {
                    kay::render::drawDebugLabels(debugDraw.labels(), renderView.camera);
                }
                imgui->addPass(graph, backbuffer);
            }
            CommandList commands = device->commandList();
            const kay::render::GraphRecording recording{settings.recording.parallel ? &*jobs : nullptr,
                                                        settings.recording.minDrawsPerPart};
            if (!graph.execute(texturePool, commands, recording))
            {
                return 1; // the graph has already logged why
            }
            device->endFrame();
            KAY_PROFILE_FRAME();
            if (capturing)
            {
                // The pool keeps the texture after the last frame, until it is destroyed.
                capturedTexture = graph.texture(frame->capture);
                capturedSize = outputSize;
            }
            // Text arrives only while an ImGui text field wants it: elsewhere the keys are the camera's.
            window->setTextInput(interfaceShown && imgui->wantsTextInput());

            // A pause, such as a minimized window, is not a frame time: the interval counts only when no
            // frame was skipped since the previous drawn one. The first interval also holds the start-up.
            if (sceneLoader && frameIntervalValid)
            {
                sceneLoader->addFrameTime(frameStopwatch.elapsedMilliseconds());
            }
            if (collectStatistics && frameIntervalValid && statistics.frameTimes.size() < kMaxFrameTimes)
            {
                statistics.frameTimes.push_back(frameStopwatch.elapsedMilliseconds());
                statistics.gameTimes.push_back(game.milliseconds());
                statistics.physicsTimes.push_back(game.physicsMilliseconds());
                statistics.cullingTimes.push_back(renderer->cullingMilliseconds());
                statistics.viewTimes.push_back(viewMilliseconds);
                for (u32 pass = 0; pass < graph.passCount(); ++pass)
                {
                    PassTimes& times = statistics.pass(graph.passName(pass));
                    times.cpuMilliseconds.push_back(graph.passCpuMilliseconds(pass));
                    times.parts = graph.passParts(pass);
                }
            }
            frameStopwatch.reset();
            frameIntervalValid = true;
            if (drawnFrames++ == 0)
            {
                startSeconds = startStopwatch.elapsedSeconds();
            }
        }
        else
        {
            frameIntervalValid = false;
            std::this_thread::sleep_for(kIdleSleep);
        }

        // beginFrame brings the times of a finished frame, usually two frames old.
        const kay::rhi::FrameTimings& timings = device->frameTimings();
        if (timings.frameNumber != lastTimedFrame)
        {
            lastTimedFrame = timings.frameNumber;
            if (quality.measuring() && !quality.addFrame(timings))
            {
                if (!applySettings())
                {
                    return 1;
                }
                if (options.measureGpu)
                {
                    measured = kay::sandbox::addToGpuList(
                        KAY_CONTENT_DIR, device->gpuInfo(), quality,
                        options.level.empty() ? options.scene : options.level, device->backbufferSize());
                    window->requestClose();
                }
            }
            // The first frame also creates the swapchain: left out, like its frame time.
            if (collectStatistics && timings.frameNumber > 1 && statistics.cpuTimes.size() < kMaxFrameTimes)
            {
                statistics.cpuTimes.push_back(timings.cpuMilliseconds);
                if (timings.latencyAvailable)
                {
                    statistics.latencies.push_back(timings.latencyMilliseconds);
                }
                if (timings.gpuTimesAvailable)
                {
                    statistics.gpuTimes.push_back(timings.gpuMilliseconds);
                    for (const kay::rhi::GpuTimerResult& timer : timings.timers)
                    {
                        statistics.pass(timer.name).gpuMilliseconds.push_back(timer.milliseconds);
                    }
                }
            }
        }

        // The panel measures even while the interface is hidden: its figures go into the title every second.
        if (panel.update(*device, drawing ? &graph : nullptr))
        {
            window->setTitle(windowTitle(panel.figures(), camera.position));
            panel.setSystemMemory(systemMemory());
        }
        // What a measure changes is not a choice of the user.
        if (rememberSettings && !quality.measuring())
        {
            settingsFile.update(kay::monotonicNanoseconds());
        }
        ++frameCount;
    }
    if (rememberSettings && !quality.measuring())
    {
        settingsFile.save(); // a failure is in the log, and is not one of the program
    }

    kay::logInfo("Exiting after {} frames, {} drawn", frameCount, drawnFrames);
    logFrameStatistics(statistics, device->isVsyncEnabled(), device->frameRateLimit(),
                       device->gpuTimersSupported());
    kay::logInfo(
        "Last frame: {} parts drawn, {} transparent draws, {} triangles, {} parts culled; {} parts into the "
        "shadow map, {} triangles; from --camera {}",
        renderer->drawCount(), renderer->transparentDrawCount(), renderer->triangleCount(),
        renderer->culledCount(), renderer->shadowDrawCount(), renderer->shadowTriangleCount(),
        cameraArgument(camera));
    if (!visibleCells.showsEverything())
    {
        kay::logInfo("Cells: {} visible of {}; hidden {} instances and {} lights, {} instances for the "
                     "shadow alone",
                     visibleCells.count(), visibleCells.cellCount(), hidden.instances, hidden.lights,
                     hidden.shadowOnly);
    }
    if (const std::optional<ExposureReading> exposure = renderer->exposure())
    {
        kay::logInfo("Exposure: {}, EV100 {:.2f} at exit", kay::render::toString(settings.exposure.mode),
                     exposure->ev100);
    }
    if (const std::optional<kay::render::LightClusterStatistics> clusters = renderer->lightClusters())
    {
        kay::logInfo("Lights: {} shaded; in a cluster {:.1f}, at most {}, {} clusters with some left out",
                     renderer->shadedLightCount(), clusters->averageLights, clusters->most,
                     clusters->overflowed);
    }
    if (textures)
    {
        const kay::render::TextureResidencyStats stats = textures->stats();
        const std::string budget =
            settings.textureStreaming
                ? std::format("of {:.0f} MiB", static_cast<f64>(stats.budgetBytes) / kBytesPerMiB)
                : std::string("streaming off");
        kay::logInfo("Textures: {} of the scene, {:.1f} MiB on the GPU; the image needs {:.1f}, {}; {} "
                     "loading, {} blurred",
                     stats.textures, static_cast<f64>(stats.residentBytes) / kBytesPerMiB,
                     static_cast<f64>(stats.wantedBytes) / kBytesPerMiB, budget, stats.loading,
                     stats.blurred);
    }
    const kay::audio::MixerStatistics mixing = audio.mixer().statistics();
    kay::logInfo("Audio: {} voices; mixing takes {:.3f}% of a core, at worst {:.3f}%; {} frames of streamed "
                 "sounds late",
                 mixing.voices, mixing.load * 100.0f, mixing.worstLoad * 100.0f, mixing.lateFrames);
    if (settings.antiAliasing == AntiAliasing::Msaa)
    {
        kay::logInfo("MSAA: {} samples per pixel", renderer->msaaSamples());
    }
    if (settings.hasDynamicResolution())
    {
        const Extent2D size = renderer->imageSize();
        kay::logInfo("Dynamic resolution: the last 3D image was {}x{}, for {} fps", size.width, size.height,
                     settings.dynamicResolution.targetFrameRate);
    }
    device->waitIdle();
    // --capture: the image of the last frame, which the texture pool still holds.
    bool captureFailed = false;
    if (capturing && !capturedTexture)
    {
        kay::logError("No frame was drawn: there is nothing to capture into {}",
                      kay::toUtf8String(options.capturePath));
        captureFailed = true;
    }
    else if (capturing)
    {
        captureFailed = !writeCapture(*device, capturedTexture, capturedSize, options.capturePath);
    }
    if (const std::optional<u64> total = kay::processMemoryBytes())
    {
        std::string parts;
        for (const SystemMemoryPart& part : systemMemory())
        {
            std::format_to(std::back_inserter(parts), "{}{} {:.2f} MiB", parts.empty() ? "" : ", ", part.name,
                           static_cast<f64>(part.bytes) / kBytesPerMiB);
        }
        kay::logInfo("System memory: {:.1f} MiB, of which {}", static_cast<f64>(*total) / kBytesPerMiB,
                     parts);
    }
    const kay::rhi::MemoryStats memory = device->memoryStats();
    kay::logInfo(
        "Video memory: {:.1f} MiB used in {:.1f} MiB reserved, budget {:.0f} MiB{}; {} buffers, {} textures",
        static_cast<f64>(memory.videoMemoryUsed) / kBytesPerMiB,
        static_cast<f64>(memory.videoMemoryReserved) / kBytesPerMiB,
        static_cast<f64>(memory.videoMemoryBudget) / kBytesPerMiB,
        memory.budgetSimulated ? " (simulated)" : "", memory.liveBuffers, memory.liveTextures);
    std::string categories;
    for (usize i = 0; i < memory.videoMemoryByCategory.size(); ++i)
    {
        std::format_to(std::back_inserter(categories), "{}{} {:.1f} MiB", i > 0 ? ", " : "",
                       kay::rhi::toString(kay::rhi::kMemoryCategories[i]),
                       static_cast<f64>(memory.videoMemoryByCategory[i]) / kBytesPerMiB);
    }
    kay::logInfo("Video memory by category: {}", categories);
    bool fileFailed = false;
    if (!options.csvPath.empty())
    {
        const auto mebibytes = [](u64 bytes)
        {
            return std::format("{:.2f}", static_cast<f64>(bytes) / kBytesPerMiB);
        };
        const kay::rhi::GpuInfo& gpu = device->gpuInfo();
        const Extent2D size = device->backbufferSize();
        const std::array<kay::sandbox::RunFact, 9> facts = {{
            {"version", "", std::string(kay::versionString())},
            {"commit", "", std::string(kay::buildCommit())},
            {"gpu", "", gpu.name},
            {"driver", "", gpu.driver},
            {"image", "", std::format("{}x{}", size.width, size.height)},
            {"frames", "", std::format("{}", drawnFrames)},
            {"start", "s", std::format("{:.3f}", startSeconds)},
            {"system memory", "MiB", mebibytes(kay::processMemoryBytes().value_or(0))},
            {"video memory", "MiB", mebibytes(memory.videoMemoryUsed)},
        }};
        fileFailed = !kay::sandbox::writeCsv(options.csvPath, facts, statistics);
    }
    if (!options.recordPath.empty())
    {
        fileFailed = !kay::sandbox::saveCameraPath(options.recordPath, recorder.path()) || fileFailed;
    }
    // Validation and loader messages fail the run, so an automated smoke test (--frames N) catches them.
    int exitCode = 0;
    if (const u32 messages = device->validationMessageCount(); messages > 0)
    {
        kay::logError("The Vulkan validation layer reported {} messages: see the log above", messages);
        exitCode = 1;
    }
    if (const u32 messages = device->loaderMessageCount(); messages > 0)
    {
        kay::logError("The Vulkan loader reported {} messages, usually a problem of the installed drivers or "
                      "layers: see the log above and ARCHITECTURE.md §9",
                      messages);
        exitCode = 1;
    }
    if (const u32 overruns = device->memoryBudgetOverruns(); overruns > 0)
    {
        kay::logError("Video memory went over the simulated budget {} times: see the log above", overruns);
        exitCode = 1;
    }
    if (!measured || captureFailed || fileFailed || (sceneLoader && sceneLoader->progress().failed > 0))
    {
        exitCode = 1; // logged already
    }
    return exitCode;
}

} // namespace

int main(int argc, char** argv)
{
    const std::optional<Options> options = parseOptions(argc, argv);
    if (!options)
    {
        std::fputs(kUsage, stderr);
        return 2;
    }
    if (options->showHelp)
    {
        std::fputs(kUsage, stdout);
        return 0;
    }
    if (options->showVersion)
    {
        const std::string version =
            std::format("kay-sandbox {} ({})\n", kay::versionString(), kay::buildCommit());
        std::fputs(version.c_str(), stdout);
        return 0;
    }
    if (options->waitForProfiler && !kay::kProfilerEnabled)
    {
        std::fputs("kay-sandbox: --wait-for-profiler needs a build with Tracy: the profile preset, or "
                   "-DKAY_TRACY=ON\n",
                   stderr);
        return 2;
    }
    if (options->cameraPath.empty())
    {
        return runSandbox(*options, std::nullopt);
    }
    const std::optional<CameraPath> path = kay::sandbox::loadCameraPath(options->cameraPath);
    if (!path)
    {
        return 1; // already logged
    }
    // The run ends with the path, unless --frames ends it before.
    Options pathOptions = *options;
    pathOptions.frameLimit = std::min<u64>(options->frameLimit, path->frames());
    return runSandbox(pathOptions, path);
}
