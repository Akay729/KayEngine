# SPDX-License-Identifier: MIT
# kay-editor: opens a level of a content folder, shows it as the game draws it, and saves it.
add_executable(kay-editor
    src/main.cpp
    src/BakePanel.cpp
    src/BakePanel.h
    src/CommandHistory.cpp
    src/CommandHistory.h
    src/Editor.cpp
    src/Editor.h
    src/EditorCommand.cpp
    src/EditorCommand.h
    src/EditorDocument.cpp
    src/EditorDocument.h
    src/EditorPreferences.cpp
    src/EditorPreferences.h
    src/Gizmo.cpp
    src/Gizmo.h
    src/InspectorPanel.cpp
    src/InspectorPanel.h
    src/LevelBake.cpp
    src/LevelBake.h
    src/LevelEdits.cpp
    src/LevelEdits.h
    src/LevelScene.cpp
    src/LevelScene.h
    src/LightmapLibrary.cpp
    src/LightmapLibrary.h
    src/Markers.cpp
    src/Markers.h
    src/MeshPicker.cpp
    src/MeshPicker.h
    src/ModelLibrary.cpp
    src/ModelLibrary.h
    src/NodeMove.cpp
    src/NodeMove.h
    src/OutlinerPanel.cpp
    src/OutlinerPanel.h
    src/PlaySession.cpp
    src/PlaySession.h
    src/PropertyGrid.cpp
    src/PropertyGrid.h
    src/Selection.cpp
    src/Selection.h
    src/ViewportPanel.cpp
    src/ViewportPanel.h
    src/ViewportTools.cpp
    src/ViewportTools.h)
target_link_libraries(kay-editor
    PRIVATE kay::core kay::math kay::platform kay::io kay::rhi kay::assets kay::scene kay::render
            kay::physics kay::audio kay::game kay-imguizmo kay-engine-options)
# Its shaders are in bin/shaders/ and its own files, the keys, in bin/content/; the levels that it edits are the
# sources, with what kay-cook has made of their models in content/.cooked/. It runs kay-cook and kay-bake of the same
# build, for the lightmaps.
add_dependencies(kay-editor kay-shaders kay-content kay-cook kay-bake)
target_compile_definitions(kay-editor PRIVATE
    "KAY_CONTENT_DIR=\"${PROJECT_SOURCE_DIR}/content\""
    "KAY_COOK_COMMAND=\"$<TARGET_FILE:kay-cook>\""
    "KAY_BAKE_COMMAND=\"$<TARGET_FILE:kay-bake>\"")
