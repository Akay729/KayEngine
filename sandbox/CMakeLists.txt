# SPDX-License-Identifier: MIT
add_executable(kay-sandbox src/main.cpp)
target_link_libraries(kay-sandbox
    PRIVATE kay::core kay::math kay::platform kay::rhi kay::assets kay::scene kay::render kay-engine-options)
# The sandbox loads bin/shaders/mesh.spv and bin/content/textures/checker.png at startup.
add_dependencies(kay-sandbox kay-shaders kay-content)
