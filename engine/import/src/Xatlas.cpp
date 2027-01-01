// SPDX-License-Identifier: MIT
// Compiles xatlas. Its include directory is a system one, so the library's own warnings do not reach the
// build.
// - Without its threads: the cooker lays out many meshes at the same time on those of the job system, and
// each
//   would start as many as the machine has.
// - Without its messages, which go through a pointer that all the threads share, and without the checks and
// the
//   list of the allocations of its Debug builds: import::unwrapLightmap looks at what comes out.
#define XA_MULTITHREADED 0
#define XA_DEBUG 0
#define XA_PROFILE 0
#define XA_DEBUG_ASSERT(expression) static_cast<void>(0)
#define XA_PRINT(...) static_cast<void>(0);
#define XA_PRINT_WARNING(...) static_cast<void>(0);
#include <xatlas.cpp>
