# SPDX-License-Identifier: MIT
add_executable(kay-sandbox src/main.cpp)
target_link_libraries(kay-sandbox PRIVATE kay::core kay::platform kay::rhi kay-engine-options)
# The sandbox loads bin/shaders/fullscreen.spv at startup.
add_dependencies(kay-sandbox kay-shaders)
