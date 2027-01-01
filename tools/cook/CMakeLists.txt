# SPDX-License-Identifier: MIT
# kay-cook, the cooker: turns the sources of a content folder into the files that the engine reads.
add_executable(kay-cook
    src/main.cpp
    src/AssetMeta.cpp
    src/AssetMeta.h
    src/Cooker.cpp
    src/Cooker.h
    src/FolderLock.cpp
    src/FolderLock.h
    src/LevelImporter.cpp
    src/LevelImporter.h
    src/SceneSettings.cpp
    src/SceneSettings.h)
target_link_libraries(kay-cook
    PRIVATE kay::core kay::math kay::io kay::assets kay::scene kay::physics kay::audio kay::import
            kay-engine-options)
