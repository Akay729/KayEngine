# SPDX-License-Identifier: MIT
# Runs kay-editor as people do, on a level made from nothing: a content folder with the scene of
# tests/import/data/, kay-cook that makes a level of it and cooks both, and ten frames of the editor, and then
# of the game in it: it fails when Vulkan has something to say.
#
#     cmake -DKAY_COOK=<kay-cook> -DKAY_EDITOR=<kay-editor> -DKAY_DATA=<tests/import/data> -DKAY_WORK=<folder>
#           -P EditorSmokeTest.cmake
cmake_minimum_required(VERSION 3.28)

set(content "${KAY_WORK}/content")
file(REMOVE_RECURSE "${content}")
foreach(name scene.gltf scene.bin rgba_2x2.png orange_16x8.jpg)
    file(COPY "${KAY_DATA}/${name}" DESTINATION "${content}/scenes")
endforeach()

execute_process(COMMAND "${KAY_COOK}" import-level "${content}" scenes/scene.gltf COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${KAY_COOK}" "${content}" COMMAND_ERROR_IS_FATAL ANY)
execute_process(
    COMMAND "${KAY_EDITOR}" --content "${content}" --level scene --window 800x600 --frames 10
        --capture "${KAY_WORK}/editor.ppm"
    COMMAND_ERROR_IS_FATAL ANY)
if(NOT EXISTS "${KAY_WORK}/editor.ppm")
    message(FATAL_ERROR "kay-editor has written no capture")
endif()
# The level has no floor: the game runs, and nobody walks.
execute_process(
    COMMAND "${KAY_EDITOR}" --content "${content}" --level scene --window 800x600 --frames 10 --play
    COMMAND_ERROR_IS_FATAL ANY)
