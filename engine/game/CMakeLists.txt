# SPDX-License-Identifier: MIT
add_library(kay-game STATIC)
add_library(kay::game ALIAS kay-game)

target_sources(kay-game
    PRIVATE
        src/ActionMap.cpp
        src/BindingsFile.cpp
        src/Body.cpp
        src/Character.cpp
        src/CharacterCameras.cpp
        src/CharacterSync.cpp
        src/ContactSounds.cpp
        src/FixedStepClock.cpp
        src/FlyCamera.cpp
        src/GameCVars.cpp
        src/HostClock.cpp
        src/InputBinding.cpp
        src/InputSettings.cpp
        src/LevelLight.cpp
        src/Motion.cpp
        src/ProbeSpheres.cpp
        src/QualityControl.cpp
        src/SceneBodies.cpp
        src/SceneView.cpp
        src/SessionCharacters.cpp
        src/SharedMotion.cpp
        src/SoundEmitter.cpp
        src/TextureStreamer.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/game/ActionMap.h
            include/kay/game/BindingsFile.h
            include/kay/game/Body.h
            include/kay/game/Character.h
            include/kay/game/CharacterCameras.h
            include/kay/game/CharacterSettings.h
            include/kay/game/CharacterSync.h
            include/kay/game/ContactSounds.h
            include/kay/game/FixedStepClock.h
            include/kay/game/FlyCamera.h
            include/kay/game/GameCVars.h
            include/kay/game/HostClock.h
            include/kay/game/InputBinding.h
            include/kay/game/InputSettings.h
            include/kay/game/LevelLight.h
            include/kay/game/Motion.h
            include/kay/game/ProbeSpheres.h
            include/kay/game/QualityControl.h
            include/kay/game/SceneBodies.h
            include/kay/game/SceneView.h
            include/kay/game/SessionCharacters.h
            include/kay/game/SharedMotion.h
            include/kay/game/SoundEmitter.h
            include/kay/game/TextureStreamer.h)

# game is where the modules that do not know each other meet (ARCHITECTURE.md §3): it moves the entities of
# scene, copies them into the RenderView of render, ties them to the bodies of physics, gives them the sounds of
# audio, and shares them with the other computers of net. It is the last module, and may use all the others.
target_link_libraries(kay-game
    PUBLIC kay::core kay::math kay::platform kay::io kay::assets kay::scene kay::render kay::physics
           kay::audio kay::net
    PRIVATE kay-engine-options)
