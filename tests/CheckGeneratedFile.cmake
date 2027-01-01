# SPDX-License-Identifier: MIT
# Makes a file of the tests again, with the script that it comes from, and compares it with the one in the
# repository: the script gives the same file every time, on every machine, and the file is up to date.
#
#     cmake -DKAY_PYTHON=<python3> -DKAY_SCRIPT=<script> [-DKAY_ARGUMENTS=<list>] -DKAY_FILE=<file>
#           -DKAY_OUTPUT=<the one made again> -P CheckGeneratedFile.cmake
set(kay_command "${KAY_PYTHON}" -I "${KAY_SCRIPT}" ${KAY_ARGUMENTS})
execute_process(COMMAND ${kay_command} --output "${KAY_OUTPUT}" RESULT_VARIABLE kay_result)
if(NOT kay_result EQUAL 0)
    message(FATAL_ERROR "${KAY_SCRIPT} failed: ${kay_result}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${KAY_OUTPUT}" "${KAY_FILE}"
    RESULT_VARIABLE kay_result)
if(NOT kay_result EQUAL 0)
    list(JOIN kay_command " " kay_command)
    message(FATAL_ERROR "${KAY_FILE} is not what the script makes. If the script has changed on purpose:\n"
        "    ${kay_command} --output ${KAY_FILE}")
endif()
