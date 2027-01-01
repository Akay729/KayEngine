# SPDX-License-Identifier: MIT
# The content of the test programs: cooked by kay-cook, in content/.cooked/, and copied as it is next to the
# executables, in bin/content/ with the same folders, where programs find it from Platform::basePath(). Only data
# files are copied: the scripts that generate them stay here.
file(GLOB_RECURSE kay_content_files CONFIGURE_DEPENDS
    RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.jpg"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.gltf"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.glb"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.bin"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.wav"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.ogg")
list(FILTER kay_content_files EXCLUDE REGEX "(^|/)\\.")
# Beside each source: its Guid and how to cook it.
file(GLOB_RECURSE kay_content_metas CONFIGURE_DEPENDS
    RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/*.meta")
# The lightmaps that kay-bake has written beside the levels: the programs read only what kay-cook makes of them.
file(GLOB_RECURSE kay_content_lightmaps CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.lightmaps")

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

# All the build folders share content/.cooked/, which holds hundreds of megabytes: bin/content/.cooked is a link to
# it. kay-cook makes again only what has changed, and two builds at once wait for each other. The package, which
# holds the same files, is there too: bin/content.kpak is a link to it.
set(kay_cooked_dir "${CMAKE_CURRENT_SOURCE_DIR}/.cooked")
set(kay_package "${kay_cooked_dir}/content.kpak")
set(kay_cook_stamp "${CMAKE_CURRENT_BINARY_DIR}/cooked.stamp")
list(TRANSFORM kay_content_files PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/" OUTPUT_VARIABLE kay_cook_sources)
list(TRANSFORM kay_content_metas PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
add_custom_command(
    OUTPUT "${kay_cook_stamp}"
    BYPRODUCTS "${kay_cooked_dir}/index.json" "${kay_package}" # made again when somebody deletes them
    COMMAND kay-cook "${CMAKE_CURRENT_SOURCE_DIR}" "${kay_cooked_dir}" --package "${kay_package}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/bin/content"
    COMMAND "${CMAKE_COMMAND}" -E create_symlink "${kay_cooked_dir}" "${CMAKE_BINARY_DIR}/bin/content/.cooked"
    COMMAND "${CMAKE_COMMAND}" -E create_symlink "${kay_package}" "${CMAKE_BINARY_DIR}/bin/content.kpak"
    COMMAND "${CMAKE_COMMAND}" -E touch "${kay_cook_stamp}"
    DEPENDS kay-cook ${kay_cook_sources} ${kay_content_metas} ${kay_content_lightmaps}
    COMMENT "Cooking the content"
    VERBATIM)

add_custom_target(kay-content ALL DEPENDS ${kay_content_outputs} "${kay_cook_stamp}" SOURCES ${kay_content_files})
