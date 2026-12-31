# SPDX-License-Identifier: MIT
add_library(kay-scene STATIC)
add_library(kay::scene ALIAS kay-scene)

target_sources(kay-scene
    PRIVATE
        src/Camera.cpp
        src/CellGraph.cpp
        src/Scene.cpp
        src/VisibleCells.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/scene/Camera.h
            include/kay/scene/CellGraph.h
            include/kay/scene/Scene.h
            include/kay/scene/VisibleCells.h)

# scene knows neither platform nor the GPU (ARCHITECTURE.md §3): the program translates keys and mouse into
# FlyCameraInput, and copies what render needs out of the scene every frame. It builds itself from assets'
# SceneAsset, and keeps assets' light description.
target_link_libraries(kay-scene
    PUBLIC kay::core kay::math kay::assets
    PRIVATE kay-engine-options)
