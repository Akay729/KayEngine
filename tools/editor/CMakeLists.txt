# SPDX-License-Identifier: MIT
# kay-editor: opens a level of a content folder, shows it as the game draws it, and saves it.
add_executable(kay-editor
    src/main.cpp
    src/Editor.cpp
    src/Editor.h
    src/EditorDocument.cpp
    src/EditorDocument.h
    src/EditorPreferences.cpp
    src/EditorPreferences.h
    src/LevelScene.cpp
    src/LevelScene.h
    src/ModelLibrary.cpp
    src/ModelLibrary.h
    src/OutlinerPanel.cpp
    src/OutlinerPanel.h
    src/ViewportPanel.cpp
    src/ViewportPanel.h)
target_link_libraries(kay-editor
    PRIVATE kay::core kay::math kay::platform kay::io kay::rhi kay::assets kay::scene kay::render
            kay::physics kay::audio kay::game kay-engine-options)
# Its shaders are in bin/shaders/ and its own files, the keys, in bin/content/; the levels that it edits are the
# sources, with what kay-cook has made of their models in content/.cooked/.
add_dependencies(kay-editor kay-shaders kay-content)
target_compile_definitions(kay-editor PRIVATE "KAY_CONTENT_DIR=\"${PROJECT_SOURCE_DIR}/content\"")
