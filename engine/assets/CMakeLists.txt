# SPDX-License-Identifier: MIT
add_library(kay-assets STATIC)
add_library(kay::assets ALIAS kay-assets)

target_sources(kay-assets
    PRIVATE
        src/Cgltf.cpp
        src/Cgltf.h
        src/Image.cpp
        src/LightsFile.cpp
        src/Mesh.cpp
        src/SceneAsset.cpp
        src/SphereGrid.cpp
        src/StbImage.cpp
        src/StbImage.h
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/assets/Image.h
            include/kay/assets/LightsFile.h
            include/kay/assets/Mesh.h
            include/kay/assets/SceneAsset.h
            include/kay/assets/SphereGrid.h)

# assets does not know the GPU (ARCHITECTURE.md §3): it depends on core and math only, so tools such as the
# future cooker can use it on machines without a GPU.
target_link_libraries(kay-assets
    PUBLIC kay::core kay::math
    PRIVATE kay-stb kay-cgltf kay-engine-options)
