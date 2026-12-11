// SPDX-License-Identifier: MIT
#pragma once

// Platform: exactly one KAY_PLATFORM_* macro is defined, to 1.
#if defined(_WIN32)
#    define KAY_PLATFORM_WINDOWS 1
#elif defined(__linux__)
#    define KAY_PLATFORM_LINUX 1
#else
#    error "KayEngine supports Windows and Linux only"
#endif

// Compiler: at most one KAY_COMPILER_* macro is defined, to 1. Clang is tested first because it also defines
// __GNUC__ (and _MSC_VER when it is clang-cl).
#if defined(__clang__)
#    define KAY_COMPILER_CLANG 1
#elif defined(__GNUC__)
#    define KAY_COMPILER_GCC 1
#elif defined(_MSC_VER)
#    define KAY_COMPILER_MSVC 1
#endif

// The build system defines KAY_ASSERTS_ENABLED (0 in Release and MinSizeRel). Elsewhere, follow NDEBUG.
#if !defined(KAY_ASSERTS_ENABLED)
#    if defined(NDEBUG)
#        define KAY_ASSERTS_ENABLED 0
#    else
#        define KAY_ASSERTS_ENABLED 1
#    endif
#endif
