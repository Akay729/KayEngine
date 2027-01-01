# SPDX-License-Identifier: MIT
add_library(kay-import STATIC)
add_library(kay::import ALIAS kay-import)

target_sources(kay-import
    PRIVATE
        src/BlockCompressor.cpp
        src/BlockCompressor.h
        src/Cells.cpp
        src/Cells.h
        src/Cgltf.cpp
        src/Cgltf.h
        src/CollisionBuilder.cpp
        src/CollisionNodes.cpp
        src/CollisionNodes.h
        src/CookedWriter.cpp
        src/Gltf.cpp
        src/ImageFile.cpp
        src/Ktx2Writer.cpp
        src/LevelImport.cpp
        src/LightmapFile.cpp
        src/LightmapUnwrap.cpp
        src/LightsFile.cpp
        src/MeshOptimizer.cpp
        src/SceneMeshes.cpp
        src/SceneMeshes.h
        src/StbImage.cpp
        src/StbImage.h
        src/StbImageResize.cpp
        src/StbImageResize.h
        src/TextureBuilder.cpp
        src/Xatlas.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/import/CollisionBuilder.h
            include/kay/import/CookedWriter.h
            include/kay/import/Gltf.h
            include/kay/import/ImageFile.h
            include/kay/import/Ktx2Writer.h
            include/kay/import/LevelImport.h
            include/kay/import/LightmapFile.h
            include/kay/import/LightmapUnwrap.h
            include/kay/import/LightsFile.h
            include/kay/import/MeshOptimizer.h
            include/kay/import/TextureBuilder.h)

# A library of its own, apart from the modules that run a game (ARCHITECTURE.md §3): a game that reads cooked
# data only does not link it, and leaves out the parsers of the source formats. No engine module uses it.
target_link_libraries(kay-import
    PUBLIC kay::core kay::assets kay::scene kay::physics
    PRIVATE kay::math kay-stb kay-stb-resize kay-bc7enc kay-cgltf kay-xatlas meshoptimizer kay-engine-options)

# The libraries that work on whole images and on whole meshes, optimized in the Debug builds too, like those of
# kay_optimize_in_debug: without, the content takes three times as long to cook.
if(NOT MSVC)
    set_source_files_properties(src/StbImage.cpp src/StbImageResize.cpp src/Xatlas.cpp
        PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Debug>:-O2>")
endif()
