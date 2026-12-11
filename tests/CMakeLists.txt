# SPDX-License-Identifier: MIT
add_executable(kay-tests
    main.cpp
    core/HandleTests.cpp
    core/LogTests.cpp
    core/FileTests.cpp
    core/TimeTests.cpp
    platform/InputTests.cpp
    rhi/DeviceTests.cpp
    rhi/PresentTests.cpp
    shaders/ShaderBuildTests.cpp)

# The tests take the warnings and the sanitizers but not kay-engine-options: they keep exceptions and RTTI,
# which doctest needs. The engine modules link kay-engine-options PRIVATE, so it does not reach this target.
target_link_libraries(kay-tests
    PRIVATE kay::core kay::platform kay::rhi doctest::doctest kay-warnings kay-sanitizers)
# Absolute path of the compiled shaders, read by ShaderBuildTests.cpp.
target_compile_definitions(kay-tests PRIVATE "KAY_SHADER_DIR=\"${KAY_SHADER_OUTPUT_DIR}\"")
add_dependencies(kay-tests kay-shaders)

add_test(NAME kay-tests COMMAND kay-tests)
# The same binary again, with only the case that needs to create the first Vulkan instance of its process.
add_test(NAME kay-tests-first-instance
    COMMAND kay-tests "--test-case=rhi::Device with a window works after a headless device without validation")
if(KAY_SANITIZERS)
    # Mesa's Vulkan drivers keep a little memory from one-time initialization. The loader unloads them when the
    # instance is destroyed, which leaves that memory unreachable, and LeakSanitizer reports it. Keeping the
    # drivers loaded until the process exits makes the memory reachable again.
    set_tests_properties(kay-tests kay-tests-first-instance
        PROPERTIES ENVIRONMENT "VK_LOADER_DISABLE_DYNAMIC_LIBRARY_UNLOADING=1")
endif()
