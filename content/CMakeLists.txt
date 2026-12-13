# SPDX-License-Identifier: MIT
# Copies the content next to the executables, in bin/content/ with the same folders, where programs find it
# from Platform::basePath(). Only data files are copied: the scripts that generate them stay here.
file(GLOB_RECURSE kay_content_files CONFIGURE_DEPENDS
    RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.jpg"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.gltf"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.glb"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.bin")

set(kay_content_outputs)
foreach(file IN LISTS kay_content_files)
    set(source "${CMAKE_CURRENT_SOURCE_DIR}/${file}")
    set(output "${CMAKE_BINARY_DIR}/bin/content/${file}")
    cmake_path(GET output PARENT_PATH outputDir)
    add_custom_command(
        OUTPUT "${output}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${outputDir}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${source}" "${output}"
        DEPENDS "${source}"
        COMMENT "Content: ${file}"
        VERBATIM)
    list(APPEND kay_content_outputs "${output}")
endforeach()

add_custom_target(kay-content ALL DEPENDS ${kay_content_outputs} SOURCES ${kay_content_files})
