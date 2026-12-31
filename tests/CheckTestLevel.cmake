# SPDX-License-Identifier: MIT
# Makes the small level of the tests again, with content/scenes/make_test_level.py, and compares it with the one
# in the repository: the script gives the same file every time, on every machine, and the file is up to date.
#
#     cmake -DKAY_PYTHON=<python3> -DKAY_SCRIPT=<make_test_level.py> -DKAY_LEVEL=<level.glb> -DKAY_OUTPUT=<file>
#           -P CheckTestLevel.cmake
set(kay_command "${KAY_PYTHON}" -I "${KAY_SCRIPT}" --plain --rooms 6)
execute_process(COMMAND ${kay_command} --output "${KAY_OUTPUT}" RESULT_VARIABLE kay_result)
if(NOT kay_result EQUAL 0)
    message(FATAL_ERROR "make_test_level.py failed: ${kay_result}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${KAY_OUTPUT}" "${KAY_LEVEL}"
    RESULT_VARIABLE kay_result)
if(NOT kay_result EQUAL 0)
    list(JOIN kay_command " " kay_command)
    message(FATAL_ERROR "${KAY_LEVEL} is not what the script makes. If the script has changed on purpose:\n"
        "    ${kay_command} --output ${KAY_LEVEL}")
endif()
