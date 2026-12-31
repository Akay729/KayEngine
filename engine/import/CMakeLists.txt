# SPDX-License-Identifier: MIT
add_library(kay-import STATIC)
add_library(kay::import ALIAS kay-import)

target_sources(kay-import
    PRIVATE
        src/Cgltf.cpp
        src/Cgltf.h
        src/CookedWriter.cpp
        src/Gltf.cpp
        src/ImageFile.cpp
        src/LightsFile.cpp
        src/MeshOptimizer.cpp
        src/StbImage.cpp
        src/StbImage.h
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/import/CookedWriter.h
            include/kay/import/Gltf.h
            include/kay/import/ImageFile.h
            include/kay/import/LightsFile.h
            include/kay/import/MeshOptimizer.h)

# A library of its own, apart from the modules that run a game (ARCHITECTURE.md §3): a game that reads cooked
# data only does not link it, and leaves out the parsers of the source formats. No engine module uses it.
target_link_libraries(kay-import
    PUBLIC kay::core kay::assets
    PRIVATE kay::math kay-stb kay-cgltf meshoptimizer kay-engine-options)
