# SPDX-License-Identifier: MIT
add_executable(kay-sandbox
    src/main.cpp
    src/CameraPath.cpp
    src/CameraPath.h
    src/ContentReloader.cpp
    src/ContentReloader.h
    src/DebugShapes.cpp
    src/DebugShapes.h
    src/FrameStatistics.cpp
    src/FrameStatistics.h
    src/GameAudio.cpp
    src/GameAudio.h
    src/GameEvents.cpp
    src/GameEvents.h
    src/GameLoop.cpp
    src/GameLoop.h
    src/Multiplayer.cpp
    src/Multiplayer.h
    src/PhysicsScene.cpp
    src/PhysicsScene.h
    src/Player.cpp
    src/Player.h
    src/PlayerInput.cpp
    src/PlayerInput.h
    src/QualitySection.cpp
    src/QualitySection.h
    src/SceneLights.cpp
    src/SceneLights.h
    src/SceneLoader.cpp
    src/SceneLoader.h
    src/ScenePhysics.cpp
    src/ScenePhysics.h
    src/SceneSetup.cpp
    src/SceneSetup.h
    src/SceneSounds.cpp
    src/SceneSounds.h
    src/SceneWindow.cpp
    src/SceneWindow.h
    src/SharedGame.cpp
    src/SharedGame.h
    src/TextureSection.cpp
    src/TextureSection.h)
target_link_libraries(kay-sandbox
    PRIVATE kay::core kay::math kay::platform kay::io kay::rhi kay::assets kay::scene kay::render
            kay::physics kay::audio kay::net kay::game kay::import kay-engine-options)
# The sandbox loads its shaders from bin/shaders/ and its content (the cube's texture, the scenes of --scene)
# from bin/content/.
add_dependencies(kay-sandbox kay-shaders kay-content)
# Where --content reads from unless it says so: the package, as a game does, in the release build, and the folder of
# the cooked files, which kay-cook changes one at a time, in the others.
target_compile_definitions(kay-sandbox PRIVATE "KAY_CONTENT_IN_PACKAGE=$<CONFIG:Release>")
# Only for development: F5 rebuilds the shaders with the CMake and the build folder that built the sandbox (one
# copied elsewhere says that it has no build folder), the lights of the scenes copied from content/ are saved
# there too, and what changes there is cooked again with the kay-cook of the same build.
target_compile_definitions(kay-sandbox PRIVATE
    "KAY_CMAKE_COMMAND=\"${CMAKE_COMMAND}\""
    "KAY_BUILD_DIR=\"${CMAKE_BINARY_DIR}\""
    "KAY_CONTENT_DIR=\"${PROJECT_SOURCE_DIR}/content\""
    "KAY_COOK_COMMAND=\"$<TARGET_FILE:kay-cook>\"")
