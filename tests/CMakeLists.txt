# SPDX-License-Identifier: MIT
add_executable(kay-tests
    main.cpp
    core/HandleTests.cpp
    core/LogTests.cpp
    core/FileTests.cpp
    core/TimeTests.cpp
    platform/InputTests.cpp
    shaders/ShaderBuildTests.cpp)

# The tests take the warnings and the sanitizers but not kay-engine-options: they keep exceptions and RTTI,
# which doctest needs. kay::core and kay::platform link kay-engine-options PRIVATE, so it does not reach
# this target.
target_link_libraries(kay-tests PRIVATE kay::core kay::platform doctest::doctest kay-warnings kay-sanitizers)
# Absolute path of the compiled shaders, read by ShaderBuildTests.cpp.
target_compile_definitions(kay-tests PRIVATE "KAY_SHADER_DIR=\"${KAY_SHADER_OUTPUT_DIR}\"")
add_dependencies(kay-tests kay-shaders)

add_test(NAME kay-tests COMMAND kay-tests)
