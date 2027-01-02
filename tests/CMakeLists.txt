# SPDX-License-Identifier: MIT
add_executable(kay-tests
    AllocationCounter.cpp
    AllocationCounter.h
    BlockDecoder.cpp
    BlockDecoder.h
    main.cpp
    ScopedLogLevel.h
    ScratchDirectory.h
    assets/ImageTests.cpp
    assets/MeshTests.cpp
    audio/AudioFixture.h
    audio/AudioSettingsTests.cpp
    audio/MixerTests.cpp
    audio/OutputTests.cpp
    audio/SoundBankTests.cpp
    audio/SoundDataTests.cpp
    audio/SoundPlayerTests.cpp
    audio/SoundStreamTests.cpp
    bake/BakeCommandTests.cpp
    bake/Bc6hEncoderTests.cpp
    bake/CornellTests.cpp
    bake/DenoiserTests.cpp
    bake/LevelLightmapTests.cpp
    bake/LightmapAtlasTests.cpp
    bake/LightmapFilterTests.cpp
    bake/LightmapGBufferTests.cpp
    bake/LightmapImageTests.cpp
    bake/LightmapSeamsTests.cpp
    bake/PathTracerTests.cpp
    bake/ProbeBuilderTests.cpp
    bake/ReflectionCaptureTests.cpp
    bake/ReflectionFilterTests.cpp
    cook/ContentFixture.h
    cook/TestLightmaps.h
    cook/CookerTests.cpp
    core/CVarTests.cpp
    core/CrashHandlerTests.cpp
    core/EnvironmentTests.cpp
    core/HandleTests.cpp
    core/HashTests.cpp
    core/JobSystemTests.cpp
    core/LinearArenaTests.cpp
    core/LogTests.cpp
    core/LogFileTests.cpp
    core/LogHistoryTests.cpp
    core/MemoryTests.cpp
    core/ProfileTests.cpp
    core/ReadOnlyFileTests.cpp
    core/ReflectionTests.cpp
    core/StackTraceTests.cpp
    core/FileTests.cpp
    core/TimeTests.cpp
    core/VersionTests.cpp
    game/ActionMapTests.cpp
    game/BindingsFileTests.cpp
    game/BodyTests.cpp
    game/CharacterTests.cpp
    game/ContactSoundsTests.cpp
    game/FixedStepClockTests.cpp
    game/FlyCameraTests.cpp
    game/GameCVarsTests.cpp
    game/HostClockTests.cpp
    game/InputBindingTests.cpp
    game/InputSettingsTests.cpp
    game/LevelLightTests.cpp
    game/MotionTests.cpp
    game/QualityControlTests.cpp
    game/SceneBodiesTests.cpp
    game/SceneViewTests.cpp
    game/SessionCharactersTests.cpp
    game/SoundEmitterTests.cpp
    game/TextureStreamerTests.cpp
    import/CellsTests.cpp
    import/CollisionBuilderTests.cpp
    import/CollisionNodesTests.cpp
    import/CookedWriterTests.cpp
    import/GltfTests.cpp
    import/ImageFileTests.cpp
    import/LevelFile.h
    import/LevelImportTests.cpp
    import/LightmapFileTests.cpp
    import/LightmapUnwrapTests.cpp
    import/LightsFileTests.cpp
    import/MeshOptimizerTests.cpp
    import/TextureBuilderTests.cpp
    io/AsyncReaderTests.cpp
    io/CompressionTests.cpp
    io/FileSystemTests.cpp
    io/JsonTests.cpp
    io/PackageTests.cpp
    io/SerializeTests.cpp
    io/SettingsFileTests.cpp
    math/BoundsTests.cpp
    math/CubemapTests.cpp
    math/MathTests.cpp
    math/PoseTests.cpp
    math/SphericalHarmonicsTests.cpp
    physics/CharacterTests.cpp
    physics/CollisionLayerTests.cpp
    physics/CollisionShapeTests.cpp
    physics/PhysicsFixture.h
    physics/PhysicsWorldTests.cpp
    net/AddressTests.cpp
    net/BitStreamTests.cpp
    net/LocalGamesTests.cpp
    net/NetFixture.h
    net/ProcessTests.cpp
    net/SessionTests.cpp
    net/SharedEventsTests.cpp
    net/SharedWorldTests.cpp
    net/TransportTests.cpp
    platform/FileDialogTests.cpp
    platform/FileWatcherTests.cpp
    platform/GamepadTests.cpp
    platform/InputTests.cpp
    platform/PlatformTests.cpp
    platform/ProcessTests.cpp
    render/AmbientOcclusionTests.cpp
    render/BrdfReference.h
    render/BrdfTests.cpp
    render/ConsoleTests.cpp
    render/DebugDrawTests.cpp
    render/DebugPanelTests.cpp
    render/DfgTableTests.cpp
    render/DynamicResolutionTests.cpp
    render/ExposureTests.cpp
    render/FrameAllocationTests.cpp
    render/FrameGeometryTests.cpp
    render/FrameHistoryTests.cpp
    render/FxaaTests.cpp
    render/GBufferTests.cpp
    render/GBufferViewTests.cpp
    render/ImGuiRendererTests.cpp
    render/LightClustersTests.cpp
    render/LightingTests.cpp
    render/LightmapTests.cpp
    render/ReferenceImageTests.cpp
    render/ReflectionsTests.cpp
    render/LightmapViewTests.cpp
    render/MsaaTests.cpp
    render/QualityPresetsTests.cpp
    render/RenderCVarsTests.cpp
    render/RenderGraphGpuTests.cpp
    render/RenderGraphTests.cpp
    render/PickingTests.cpp
    render/RendererTests.cpp
    render/ShadowTests.cpp
    render/TaaTests.cpp
    render/UpscalerTests.cpp
    render/VelocityTests.cpp
    render/RenderSettingsTests.cpp
    render/SmaaTests.cpp
    render/SphereGridTests.cpp
    render/TextureResidencyTests.cpp
    render/TimingAveragesTests.cpp
    render/TonemapReference.h
    render/TonemapTests.cpp
    render/TransparentTests.cpp
    rhi/BufferTests.cpp
    rhi/CompressedTextureTests.cpp
    rhi/CubeTextureTests.cpp
    rhi/DeviceTests.cpp
    rhi/DrawTests.cpp
    rhi/MarkerTests.cpp
    rhi/PresentFixture.h
    rhi/PresentTests.cpp
    rhi/RayQueryTests.cpp
    rhi/RenderingPartsTests.cpp
    rhi/ShaderReloadTests.cpp
    rhi/TextureReplaceTests.cpp
    rhi/TextureTests.cpp
    rhi/TimerTests.cpp
    rhi/UploadTests.cpp
    editor/CommandHistoryTests.cpp
    editor/EditorDocumentTests.cpp
    editor/EditorTests.cpp
    editor/LevelBakeTests.cpp
    editor/LevelEditsTests.cpp
    editor/NodeMoveTests.cpp
    editor/OutlinerPanelTests.cpp
    editor/PlaySessionTests.cpp
    editor/PropertyGridTests.cpp
    editor/SelectionTests.cpp
    editor/ViewportToolsTests.cpp
    sandbox/CameraPathTests.cpp
    sandbox/ContentReloaderTests.cpp
    sandbox/DebugShapesTests.cpp
    sandbox/GameLoopTests.cpp
    sandbox/LevelSetupTests.cpp
    sandbox/PhysicsSceneTests.cpp
    sandbox/PlayerInputTests.cpp
    sandbox/FrameStatisticsTests.cpp
    sandbox/GameAudioTests.cpp
    sandbox/GameEventsTests.cpp
    sandbox/MultiplayerTests.cpp
    sandbox/PlayerTests.cpp
    sandbox/SceneLightsTests.cpp
    sandbox/SceneLoaderTests.cpp
    sandbox/ScenePhysicsTests.cpp
    sandbox/SceneSetupTests.cpp
    sandbox/SharedGameTests.cpp
    sandbox/SceneWindowTests.cpp
    scene/CameraTests.cpp
    scene/CellGraphTests.cpp
    scene/CommandBufferTests.cpp
    scene/LevelLightmapsTests.cpp
    scene/LevelProbesTests.cpp
    scene/LevelReflectionsTests.cpp
    scene/LevelTests.cpp
    scene/SceneTests.cpp
    scene/TestLevelTests.cpp
    scene/VisibleCellsTests.cpp
    scene/WorldTests.cpp
    shaders/ShaderBuildTests.cpp)

# The tests take the warnings, the sanitizers and the target architecture but not kay-engine-options: they keep
# exceptions and RTTI, which doctest needs. The engine modules link kay-engine-options PRIVATE, so it does not
# reach this target. SDL is here for the virtual joystick of platform/GamepadTests.cpp: the engine uses it in
# platform alone.
target_link_libraries(kay-tests
    PRIVATE kay::core kay::math kay::platform kay::io kay::rhi kay::assets kay::scene kay::render
            kay::physics kay::audio kay::net kay::game kay::import kay::bake SDL3::SDL3 doctest::doctest kay-bc7enc meshoptimizer
            kay-flip kay-stb kay-imguizmo kay-warnings kay-sanitizers kay-architecture)
# Shared test helpers (ScopedLogLevel.h, ScratchDirectory.h) are included from any subfolder.
target_include_directories(kay-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
# Everything of the sandbox but its main loop is compiled into the tests too, which check it (tests/sandbox/):
# the setup of the scenes, their lights, what moves in them, the window "Scene" and the shapes of the debug
# drawing.
target_sources(kay-tests PRIVATE "${PROJECT_SOURCE_DIR}/sandbox/src/CameraPath.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/ContentReloader.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/DebugShapes.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/FrameStatistics.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/GameAudio.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/GameLoop.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/Multiplayer.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/PhysicsScene.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/GameEvents.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/Player.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/PlayerInput.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/SceneLights.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/SceneLoader.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/ScenePhysics.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/SceneSetup.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/SceneSounds.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/SceneWindow.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/QualitySection.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/SharedGame.cpp"
                                 "${PROJECT_SOURCE_DIR}/sandbox/src/TextureSection.cpp")
target_include_directories(kay-tests PRIVATE "${PROJECT_SOURCE_DIR}/sandbox/src")
# And everything of kay-cook but its command line (tests/cook/).
target_sources(kay-tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/cook/src/AssetMeta.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/cook/src/Cooker.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/cook/src/FolderLock.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/cook/src/LevelImporter.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/cook/src/SceneSettings.cpp")
target_include_directories(kay-tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/cook/src")
# And of kay-bake (tests/bake/).
target_sources(kay-tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/bake/program/BakeCommand.cpp")
target_include_directories(kay-tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/bake/program")
# And everything of kay-editor but its window and its loop (tests/editor/).
target_sources(kay-tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/editor/src/BakePanel.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/CommandHistory.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/Editor.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/EditorCommand.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/EditorDocument.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/EditorPreferences.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/Gizmo.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/InspectorPanel.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/LevelBake.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/LevelEdits.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/LevelScene.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/LightmapLibrary.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/Markers.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/MeshPicker.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/ModelLibrary.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/NodeMove.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/OutlinerPanel.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/PlaySession.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/PropertyGrid.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/Selection.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/ViewportPanel.cpp"
                                 "${PROJECT_SOURCE_DIR}/tools/editor/src/ViewportTools.cpp")
target_include_directories(kay-tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/editor/src")
# The records of a package, which the tests change to make one that is wrong.
target_include_directories(kay-tests PRIVATE "${PROJECT_SOURCE_DIR}/engine/io/src")
# Shaders used only by the tests, compiled like the engine's (shaders/ stays the import root).
set(kay_test_shader_dir "${CMAKE_CURRENT_BINARY_DIR}/shaders")
kay_add_shaders(kay-test-shaders
    OUTPUT_DIR "${kay_test_shader_dir}"
    SOURCES shaders/brdf_test.slang shaders/buffer_test.slang shaders/cube_read_test.slang shaders/draw_test.slang
            shaders/frame_test.slang shaders/fullscreen_test.slang shaders/gbuffer_fill_test.slang
            shaders/graph_test.slang shaders/mesh_test.slang shaders/ray_query_test.slang
            shaders/reflections_test.slang
            shaders/reload_green.slang shaders/reload_red.slang shaders/sampling_test.slang
            shaders/shadow_compare_test.slang shaders/texel_read_test.slang shaders/texture_read_test.slang
            shaders/timer_test.slang shaders/tonemap_test.slang)

# Absolute paths of the compiled shaders, the engine's and the tests', of this folder, whose data/
# subfolders hold the test files, of the content of the repository, of the folder for the images that differ
# from the saved ones, of cmake, the program the platform::Process tests run, of kay-cook, which the sandbox
# runs when the content changes, and of kay-bake, which the editor runs; the version of project(), which
# kay/core/Version.h must give.
target_compile_definitions(kay-tests PRIVATE
    "KAY_SHADER_DIR=\"${KAY_SHADER_OUTPUT_DIR}\""
    "KAY_TEST_SHADER_DIR=\"${kay_test_shader_dir}\""
    "KAY_TEST_DATA_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\""
    "KAY_TEST_CONTENT_DIR=\"${PROJECT_SOURCE_DIR}/content\""
    "KAY_TEST_IMAGE_DIR=\"${CMAKE_BINARY_DIR}/test-images\""
    "KAY_CMAKE_COMMAND=\"${CMAKE_COMMAND}\""
    "KAY_COOK_COMMAND=\"$<TARGET_FILE:kay-cook>\""
    "KAY_BAKE_COMMAND=\"$<TARGET_FILE:kay-bake>\""
    "KAY_TEST_PROJECT_VERSION=\"${PROJECT_VERSION}\"")
add_dependencies(kay-tests kay-bake kay-cook kay-shaders kay-test-shaders)

add_test(NAME kay-tests COMMAND kay-tests)
# The same binary again, with only the case that needs to create the first Vulkan instance of its process.
add_test(NAME kay-tests-first-instance
    COMMAND kay-tests "--test-case=rhi::Device with a window works after a headless device without validation")

# Tracy reaches the programs only with KAY_TRACY. Without it no symbol of the tests or of the sandbox may contain
# "tracy". With it Tracy's symbols must be there, in at least one of them, which shows that the check sees them
# (tests/CheckTracySymbols.cmake).
if(CMAKE_NM AND NOT WIN32)
    set(kay_symbol_binaries "$<TARGET_FILE:kay-tests>")
    if(TARGET kay-sandbox)
        string(APPEND kay_symbol_binaries ",$<TARGET_FILE:kay-sandbox>")
    endif()
    if(TARGET kay-editor)
        string(APPEND kay_symbol_binaries ",$<TARGET_FILE:kay-editor>")
    endif()
    add_test(NAME kay-tracy-symbols
        COMMAND "${CMAKE_COMMAND}" "-DKAY_NM=${CMAKE_NM}" "-DKAY_TRACY=${KAY_TRACY}"
            "-DKAY_BINARIES=${kay_symbol_binaries}" -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckTracySymbols.cmake")
endif()

# The editor, from a level that kay-cook makes to ten frames on a window that nobody sees.
set(kay_editor_tests)
if(TARGET kay-editor)
    set(kay_editor_work "${CMAKE_CURRENT_BINARY_DIR}/editor-smoke")
    add_test(NAME kay-editor-smoke
        COMMAND "${CMAKE_COMMAND}" "-DKAY_COOK=$<TARGET_FILE:kay-cook>" "-DKAY_EDITOR=$<TARGET_FILE:kay-editor>"
            "-DKAY_DATA=${CMAKE_CURRENT_SOURCE_DIR}/import/data" "-DKAY_WORK=${kay_editor_work}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/editor/EditorSmokeTest.cmake")
    set_property(TEST kay-editor-smoke PROPERTY ENVIRONMENT
        "SDL_VIDEO_DRIVER=offscreen" "XDG_DATA_HOME=${kay_editor_work}/user")
    set(kay_editor_tests kay-editor-smoke)
endif()

# Loads the content of the sandbox from its package, with kay::io and kay::assets alone: that it links without
# kay::import is part of the test.
set(kay_package_tests)
if(TARGET kay-content)
    add_executable(kay-package-check package/PackageCheck.cpp)
    target_link_libraries(kay-package-check PRIVATE kay::core kay::io kay::assets kay-engine-options)
    add_dependencies(kay-package-check kay-content)
    add_test(NAME kay-package-check COMMAND kay-package-check "${CMAKE_BINARY_DIR}/bin/content.kpak")
    set(kay_package_tests kay-package-check)
endif()

# The level and the Cornell box that the tests read are what the scripts make. Without Python 3 the checks are
# not there: the files are.
# kay_add_generated_file_test(<entry> <script> <file> <argument of the script>...)
find_package(Python3 COMPONENTS Interpreter)
function(kay_add_generated_file_test entry script file)
    cmake_path(GET file FILENAME name)
    add_test(NAME ${entry}
        COMMAND "${CMAKE_COMMAND}" "-DKAY_PYTHON=${Python3_EXECUTABLE}" "-DKAY_SCRIPT=${script}"
            "-DKAY_ARGUMENTS=${ARGN}" "-DKAY_FILE=${CMAKE_CURRENT_SOURCE_DIR}/${file}"
            "-DKAY_OUTPUT=${CMAKE_CURRENT_BINARY_DIR}/${name}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckGeneratedFile.cmake")
endfunction()
if(Python3_Interpreter_FOUND)
    kay_add_generated_file_test(kay-test-level "${PROJECT_SOURCE_DIR}/content/scenes/make_test_level.py"
        scene/data/level.glb --plain --rooms 6)
    kay_add_generated_file_test(kay-test-cornell "${CMAKE_CURRENT_SOURCE_DIR}/bake/data/make_cornell.py"
        bake/data/cornell.glb)
endif()

# The measures of the performance (tests/perf/run.py), which only mean something on an idle machine, in the release
# build: not in a normal run of ctest, only with `ctest --test-dir build/release -C perf`.
if(Python3_Interpreter_FOUND)
    add_test(NAME kay-perf
        COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/perf/run.py" "$<TARGET_FILE:kay-sandbox>"
                "--output=${CMAKE_BINARY_DIR}/perf"
        CONFIGURATIONS perf)
    set_tests_properties(kay-perf PROPERTIES LABELS perf RUN_SERIAL TRUE TIMEOUT 1800)
endif()

# Cases that need a changed environment: skipped in the normal run, each one run in an entry of its own.
# kay_add_environment_test(<entry> <test case> <VARIABLE=value>...)
set(kay_environment_tests)
function(kay_add_environment_test entry test_case)
    add_test(NAME ${entry} COMMAND kay-tests --no-skip "--test-case=${test_case}")
    set_property(TEST ${entry} PROPERTY ENVIRONMENT ${ARGN})
    set(kay_environment_tests ${kay_environment_tests} ${entry} PARENT_SCOPE)
endfunction()

kay_add_environment_test(kay-tests-vram-budget
    "rhi::Device: KAY_VRAM_BUDGET_MB counts the allocations over the budget"
    "KAY_VRAM_BUDGET_MB=16")
kay_add_environment_test(kay-tests-vram-budget-invalid
    "rhi::Device: an invalid KAY_VRAM_BUDGET_MB makes create fail"
    "KAY_VRAM_BUDGET_MB=16MB")
kay_add_environment_test(kay-tests-transfer-queue-off
    "rhi::Device: with KAY_TRANSFER_QUEUE=0 the uploads run on the graphics queue"
    "KAY_TRANSFER_QUEUE=0")
kay_add_environment_test(kay-tests-unknown-gpu
    "rhi::Device: KAY_GPU naming no GPU makes create fail"
    "KAY_GPU=no GPU has this name")

# The paths below use the ':' separator of Linux; on Windows these entries are not registered yet.
if(NOT WIN32)
    set(kay_no_layers_dir "${CMAKE_CURRENT_BINARY_DIR}/no-vulkan-layers")
    file(MAKE_DIRECTORY "${kay_no_layers_dir}")
    foreach(copy a b)
        file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/rhi/data/duplicate_layer.json"
            DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/duplicate-layer-${copy}")
    endforeach()

    kay_add_environment_test(kay-tests-no-validation-layer
        "rhi::Device: asking for validation without the layer fails"
        "VK_LAYER_PATH=${kay_no_layers_dir}")
    kay_add_environment_test(kay-tests-no-validation-layer-allowed
        "rhi::Device: KAY_ALLOW_NO_VALIDATION=1 starts without the validation layer"
        "VK_LAYER_PATH=${kay_no_layers_dir}" "KAY_ALLOW_NO_VALIDATION=1")
    kay_add_environment_test(kay-tests-user-data-path
        "platform::Platform: userDataPath is a folder under XDG_DATA_HOME"
        "XDG_DATA_HOME=${CMAKE_CURRENT_BINARY_DIR}/user-data")
    kay_add_environment_test(kay-tests-loader-messages
        "rhi::Device: loader warnings are counted apart from validation messages"
        "VK_ADD_IMPLICIT_LAYER_PATH=${CMAKE_CURRENT_BINARY_DIR}/duplicate-layer-a:${CMAKE_CURRENT_BINARY_DIR}/duplicate-layer-b")

    # The dialogs of the files: those of a program that stands for zenity (tests/platform/zenity), and none.
    kay_add_environment_test(kay-tests-file-dialog
        "platform::FileDialog: it gives the file that the user chooses"
        "SDL_FILE_DIALOG_DRIVER=zenity" "PATH=${CMAKE_CURRENT_SOURCE_DIR}/platform/zenity:$ENV{PATH}")
    kay_add_environment_test(kay-tests-no-file-dialog
        "platform::FileDialog: without a dialog it fails"
        "SDL_FILE_DIALOG_DRIVER=none-of-them")

    # No sound server, and an ALSA that knows no device.
    kay_add_environment_test(kay-tests-no-audio-device
        "audio::Output: without a device it plays to nothing"
        "PULSE_SERVER=${CMAKE_CURRENT_BINARY_DIR}/no-pulse-server" "ALSA_CONFIG_PATH=/dev/null")

    # A driver that refuses every instance with VK_ERROR_INCOMPATIBLE_DRIVER, as Mesa's Dozen does outside
    # WSL, added to the real ones: the loader's warning about it must not count as a message.
    add_library(kay-test-incompatible-driver MODULE rhi/IncompatibleDriver.cpp)
    target_link_libraries(kay-test-incompatible-driver PRIVATE Vulkan::Headers kay-warnings)
    set_target_properties(kay-test-incompatible-driver PROPERTIES CXX_VISIBILITY_PRESET hidden)
    set(kay_incompatible_driver_manifest
        "${CMAKE_CURRENT_BINARY_DIR}/incompatible-driver/incompatible_icd.json")
    file(GENERATE OUTPUT "${kay_incompatible_driver_manifest}" CONTENT
        "{\"file_format_version\": \"1.0.0\", \"ICD\": {\"api_version\": \"1.4.0\",
  \"library_path\": \"$<TARGET_FILE:kay-test-incompatible-driver>\"}}\n")
    add_dependencies(kay-tests kay-test-incompatible-driver)
    kay_add_environment_test(kay-tests-incompatible-driver
        "rhi::Device: a driver that does not run on this machine is skipped without counting a message"
        "VK_ADD_DRIVER_FILES=${kay_incompatible_driver_manifest}")
endif()

# A --test-case filter that matches nothing exits with 0, so these entries would pass without running
# anything: each must report exactly one case, passed. With this property ctest ignores the exit code, so
# sanitizer reports, which only change the exit code, are caught by their text instead.
set_tests_properties(kay-tests-first-instance ${kay_environment_tests} PROPERTIES
    PASS_REGULAR_EXPRESSION "test cases: +1 \\| +1 passed \\| +0 failed"
    FAIL_REGULAR_EXPRESSION "Sanitizer|runtime error:")

# The cases that need ray queries, once more: on the AMD GPUs without the hardware for them, RADV has them only
# when it is asked. The other drivers do not know the variable. Without a case to run the entry fails.
add_test(NAME kay-tests-ray-queries COMMAND kay-tests "--test-case=*ray queries*,bake::PathTracer*,bake::bakeLevel*,editor::LevelBake*")
set_property(TEST kay-tests-ray-queries PROPERTY ENVIRONMENT "RADV_EXPERIMENTAL=emulate_rt")
set_property(TEST kay-tests-ray-queries PROPERTY FAIL_REGULAR_EXPRESSION "test cases: +0 ")
set(kay_extra_suites kay-tests-ray-queries)

# The whole suite again on Mesa's software rasterizer (llvmpipe), when its driver is installed: a second
# implementation catches what one driver lets through, and llvmpipe runs on any machine.
if(NOT WIN32)
    file(GLOB kay_llvmpipe_icds
        /usr/share/vulkan/icd.d/lvp_icd*.json /usr/local/share/vulkan/icd.d/lvp_icd*.json
        /etc/vulkan/icd.d/lvp_icd*.json)
    if(kay_llvmpipe_icds)
        add_test(NAME kay-tests-llvmpipe COMMAND kay-tests)
        set_property(TEST kay-tests-llvmpipe PROPERTY ENVIRONMENT "KAY_GPU=llvmpipe")
        list(APPEND kay_extra_suites kay-tests-llvmpipe)
    else()
        message(STATUS "llvmpipe not found: the kay-tests-llvmpipe entry is not registered")
    endif()
endif()

if(KAY_SANITIZERS)
    # Mesa's Vulkan drivers keep a little memory from one-time initialization. The loader unloads them when the
    # instance is destroyed, which leaves that memory unreachable, and LeakSanitizer reports it. Keeping the
    # drivers loaded until the process exits makes the memory reachable again. Leaks that stay inside a driver
    # anyway, like NVIDIA's, are listed in lsan.supp.
    foreach(test IN ITEMS kay-tests kay-tests-first-instance LISTS kay_environment_tests kay_extra_suites
            kay_package_tests kay_editor_tests)
        set_property(TEST ${test} APPEND PROPERTY ENVIRONMENT
            "VK_LOADER_DISABLE_DYNAMIC_LIBRARY_UNLOADING=1"
            "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/lsan.supp"
            # ThreadSanitizer (KAY_SANITIZERS=thread): the races it reports inside the libraries, explained there.
            "TSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/tsan.supp")
    endforeach()
endif()
