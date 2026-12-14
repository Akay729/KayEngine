# SPDX-License-Identifier: MIT
add_executable(kay-sandbox src/main.cpp src/SceneView.cpp src/SceneView.h)
target_link_libraries(kay-sandbox
    PRIVATE kay::core kay::math kay::platform kay::rhi kay::assets kay::scene kay::render kay-engine-options)
# The sandbox loads bin/shaders/mesh.spv and bin/content/textures/checker.png at startup.
add_dependencies(kay-sandbox kay-shaders kay-content)
# F5 rebuilds the shaders with the CMake and the build folder that built the sandbox (only for development:
# a sandbox copied elsewhere says that it has no build folder).
target_compile_definitions(kay-sandbox PRIVATE
    "KAY_CMAKE_COMMAND=\"${CMAKE_COMMAND}\""
    "KAY_BUILD_DIR=\"${CMAKE_BINARY_DIR}\"")
