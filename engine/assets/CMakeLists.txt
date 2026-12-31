# SPDX-License-Identifier: MIT
add_library(kay-assets STATIC)
add_library(kay::assets ALIAS kay-assets)

target_sources(kay-assets
    PRIVATE
        src/Image.cpp
        src/Mesh.cpp
        src/SceneAsset.cpp
        src/SphereGrid.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/assets/Image.h
            include/kay/assets/Mesh.h
            include/kay/assets/SceneAsset.h
            include/kay/assets/SphereGrid.h)

# assets does not know the GPU (ARCHITECTURE.md §3), so tools such as the cooker can use it on machines without
# one. The source formats (glTF, PNG, JPEG) are read by engine/import, not here.
target_link_libraries(kay-assets
    PUBLIC kay::core kay::math
    PRIVATE kay-engine-options)
