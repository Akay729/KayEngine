# SPDX-License-Identifier: MIT
# The ctest entry kay-tracy-symbols: Tracy reaches the programs only in the builds with KAY_TRACY (the profile
# preset).
#   cmake -DKAY_NM=<nm> -DKAY_TRACY=<ON|OFF> -DKAY_BINARIES=<file>[,<file>...] -P CheckTracySymbols.cmake
# Without KAY_TRACY no symbol of any binary may contain "tracy", in any case. With it at least one binary must
# contain Tracy's symbols, which shows that the check sees them: not every binary has to, because Tracy's client
# is a static library, and a program contains it only when it uses something the client defines (the macros, or
# dlclose(), which the client replaces). A binary without the engine's own symbols, a stripped one, would pass for
# the wrong reason: it fails.
#
# The rule for the engine's code: in the builds without Tracy no identifier that becomes a symbol may contain
# "tracy", in any case (functions, classes, constants that are used, lambdas inside named functions). Code that
# exists only for Tracy goes under #if KAY_TRACY_ENABLED, or in files compiled only with KAY_TRACY. String
# literals do not matter: they are not symbols.
if(NOT KAY_NM OR NOT KAY_BINARIES)
    message(FATAL_ERROR "CheckTracySymbols.cmake: KAY_NM and KAY_BINARIES are required")
endif()
string(REPLACE "," ";" binaries "${KAY_BINARIES}")
set(tracyFound FALSE)
foreach(binary IN LISTS binaries)
    execute_process(COMMAND "${KAY_NM}" -C "${binary}"
        OUTPUT_VARIABLE symbols ERROR_VARIABLE errors RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${KAY_NM} failed on ${binary}: ${errors}")
    endif()
    string(FIND "${symbols}" "kay::" engineSymbol)
    if(engineSymbol EQUAL -1)
        message(FATAL_ERROR "${binary} has no symbol of the engine: the check cannot see what it contains")
    endif()
    # A literal pattern is found in one pass, even in the 6 MB that nm prints for the tests of a debug build.
    string(TOLOWER "${symbols}" lowered)
    string(REGEX MATCHALL "tracy" matches "${lowered}")
    list(LENGTH matches count)
    if(count GREATER 0)
        set(tracyFound TRUE)
        if(NOT KAY_TRACY)
            # Printed apart: an error message would reflow the lines.
            execute_process(COMMAND "${KAY_NM}" -C "${binary}" COMMAND grep -i -m 10 tracy OUTPUT_VARIABLE found)
            message(STATUS "The first symbols of Tracy in ${binary}:\n${found}")
            message(FATAL_ERROR "${binary} contains symbols of Tracy, but KAY_TRACY is OFF")
        endif()
    endif()
    message(STATUS "${binary}: \"tracy\" appears ${count} times in its symbols")
endforeach()
if(KAY_TRACY AND NOT tracyFound)
    message(FATAL_ERROR "No binary contains symbols of Tracy, but KAY_TRACY is ON: the check would not see them")
endif()
