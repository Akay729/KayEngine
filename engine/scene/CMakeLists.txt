# SPDX-License-Identifier: MIT
add_library(kay-scene STATIC)
add_library(kay::scene ALIAS kay-scene)

target_sources(kay-scene
    PRIVATE
        src/Camera.cpp
        src/CellGraph.cpp
        src/CommandBuffer.cpp
        src/Level.cpp
        src/LevelLightmaps.cpp
        src/LevelProbes.cpp
        src/LevelReflections.cpp
        src/Reflection.cpp
        src/Scene.cpp
        src/VisibleCells.cpp
        src/World.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/scene/Camera.h
            include/kay/scene/CellGraph.h
            include/kay/scene/CommandBuffer.h
            include/kay/scene/ComponentStore.h
            include/kay/scene/Components.h
            include/kay/scene/Entity.h
            include/kay/scene/Level.h
            include/kay/scene/LevelLightmaps.h
            include/kay/scene/LevelProbes.h
            include/kay/scene/LevelReflections.h
            include/kay/scene/Reflection.h
            include/kay/scene/Scene.h
            include/kay/scene/VisibleCells.h
            include/kay/scene/World.h)

# scene knows neither platform nor the GPU (ARCHITECTURE.md §3): game moves its entities, and copies what render
# needs out of it every frame. It builds itself from assets' SceneAsset, and keeps assets' light description. io
# reads and writes its levels.
target_link_libraries(kay-scene
    PUBLIC kay::core kay::math kay::assets
    PRIVATE kay::io kay-engine-options)
