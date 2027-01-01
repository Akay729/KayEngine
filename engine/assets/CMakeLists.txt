# SPDX-License-Identifier: MIT
add_library(kay-assets STATIC)
add_library(kay::assets ALIAS kay-assets)

target_sources(kay-assets
    PRIVATE
        src/CookedAssets.cpp
        src/CookedFile.cpp
        src/CookedIndex.cpp
        src/Image.cpp
        src/Ktx2.cpp
        src/LightProbes.cpp
        src/Lightmaps.cpp
        src/ReflectionProbes.cpp
        src/Mesh.cpp
        src/Reflection.cpp
        src/SceneAsset.cpp
        src/SphereGrid.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/assets/CookedAssets.h
            include/kay/assets/CookedFile.h
            include/kay/assets/CookedIndex.h
            include/kay/assets/CookedRecords.h
            include/kay/assets/Image.h
            include/kay/assets/Ktx2.h
            include/kay/assets/LightProbes.h
            include/kay/assets/Lightmaps.h
            include/kay/assets/ReflectionProbes.h
            include/kay/assets/Mesh.h
            include/kay/assets/Reflection.h
            include/kay/assets/SceneAsset.h
            include/kay/assets/SphereGrid.h)

# assets does not know the GPU (ARCHITECTURE.md §3), so tools such as the cooker can use it on machines without
# one. The source formats (glTF, PNG, JPEG) are read by engine/import, not here.
target_link_libraries(kay-assets
    PUBLIC kay::core kay::math kay::io
    # Only its decoders: the encoders and the optimizers are for engine/import.
    PRIVATE meshoptimizer kay-engine-options)
