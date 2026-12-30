// SPDX-License-Identifier: MIT
// Profiling with Tracy (https://github.com/wolfpld/tracy) in the builds with KAY_TRACY, the profile preset.
// Without it every macro below does nothing, and the programs contain nothing of Tracy (ctest entry
// kay-tracy-symbols).
//
//   KAY_PROFILE_ZONE("Name")        a zone from here to the end of the scope; the name is a string literal
//   KAY_PROFILE_ZONE_DYNAMIC(name)  the same with a name known only at run time (anything that converts to
//                                   std::string_view, computed only with Tracy): Tracy copies the name at
//                                   every zone, so it is for a few zones per frame, like the passes of the
//                                   render graph
//   KAY_PROFILE_FRAME()             the end of a frame: once per frame, right after Device::endFrame
//   KAY_PROFILE_THREAD(name)        names the calling thread for Tracy, which also gives the name to the
//                                   system (15 characters on Linux): once, at the start of a thread the
//                                   engine creates. Never on the main thread: on Linux its name is the
//                                   process's. Without Tracy it does nothing, so a thread that needs its
//                                   system name in every build also sets it itself
//   KAY_PROFILE_ALLOCATION(id, bytes, pool)
//                                   memory taken from `pool`, which Tracy shows apart from the others; `id`
//                                   is a pointer that no other live allocation of the pool has, not
//                                   necessarily its address: for the memory of the GPU any handle will do.
//                                   `pool` is always the same literal: Tracy tells the pools apart by the
//                                   address of their name
//   KAY_PROFILE_FREE(id, pool)      the same memory given back. Tracy ignores what was taken before the
//                                   profiler connected
//   KAY_PROFILE_CONNECTED()         whether a profiler is connected; always false without Tracy
//   kay::kProfilerEnabled           whether the build has Tracy
//
// Zones nest; for part of a function, open a block. Tracy collects nothing until a profiler connects
// (TRACY_ON_DEMAND) and accepts only profilers on this machine (TRACY_ONLY_LOCALHOST): until then a zone
// costs the check of a flag.
//
// In the builds without Tracy no identifier that becomes a symbol may contain "tracy", in any case, or
// kay-tracy-symbols fails: code that exists only for Tracy goes under #if KAY_TRACY_ENABLED, or in files
// compiled only with KAY_TRACY.
#pragma once

#include <string_view>

#include "kay/core/Types.h"

#ifndef KAY_TRACY_ENABLED
#    error "KAY_TRACY_ENABLED comes from kay-core (engine/core/CMakeLists.txt)"
#endif

namespace kay
{
inline constexpr bool kProfilerEnabled = KAY_TRACY_ENABLED != 0;
} // namespace kay

#if KAY_TRACY_ENABLED

#    include <cstring>

#    include <tracy/Tracy.hpp>

namespace kay::detail
{
// The zone of KAY_PROFILE_ZONE_DYNAMIC. The name is a parameter of the constructor, so that a temporary (a
// string built for the zone) lives until Tracy has copied it.
class ProfileZoneDynamic
{
public:
    ProfileZoneDynamic(u32 line, const char* file, usize fileSize, const char* function, usize functionSize,
                       std::string_view name)
        : m_zone(line, file, fileSize, function, functionSize, name.data(), name.size(), TRACY_CALLSTACK,
                 true)
    {
    }

private:
    ::tracy::ScopedZone m_zone;
};
} // namespace kay::detail

// A name per line, so that nested zones do not shadow one another.
#    define KAY_PROFILE_CONCAT_INNER(a, b) a##b
#    define KAY_PROFILE_CONCAT(a, b) KAY_PROFILE_CONCAT_INNER(a, b)

#    define KAY_PROFILE_ZONE(name) ZoneNamedN(KAY_PROFILE_CONCAT(kayProfileZone, __LINE__), name, true)
#    define KAY_PROFILE_ZONE_DYNAMIC(name)                                                                   \
        ::kay::detail::ProfileZoneDynamic KAY_PROFILE_CONCAT(kayProfileZone, __LINE__)(                      \
            TracyLine, TracyFile, ::std::strlen(TracyFile), TracyFunction, ::std::strlen(TracyFunction),     \
            name)
#    define KAY_PROFILE_FRAME() FrameMark
#    define KAY_PROFILE_THREAD(name) ::tracy::SetThreadName(name)
#    define KAY_PROFILE_ALLOCATION(id, bytes, pool) TracyAllocN(id, bytes, pool)
#    define KAY_PROFILE_FREE(id, pool) TracyFreeN(id, pool)
#    define KAY_PROFILE_CONNECTED() TracyIsConnected

#else

namespace kay::detail
{
// Only inside sizeof, never called or defined: they take what the builds with Tracy take, and nothing else,
// so that a build without Tracy refuses the names that a build with Tracy refuses, without computing them.
template <usize N>
char profileZoneName(const char (&name)[N]);
char profileZoneDynamicName(std::string_view name);
char profileThreadName(const char* name);
char profileAllocation(const void* id, usize bytes, const char* pool);
char profileFree(const void* id, const char* pool);
} // namespace kay::detail

#    define KAY_PROFILE_ZONE(name) static_cast<void>(sizeof(::kay::detail::profileZoneName(name)))
#    define KAY_PROFILE_ZONE_DYNAMIC(name)                                                                   \
        static_cast<void>(sizeof(::kay::detail::profileZoneDynamicName(name)))
#    define KAY_PROFILE_FRAME() static_cast<void>(0)
#    define KAY_PROFILE_THREAD(name) static_cast<void>(sizeof(::kay::detail::profileThreadName(name)))
#    define KAY_PROFILE_ALLOCATION(id, bytes, pool)                                                          \
        static_cast<void>(sizeof(::kay::detail::profileAllocation(id, bytes, pool)))
#    define KAY_PROFILE_FREE(id, pool) static_cast<void>(sizeof(::kay::detail::profileFree(id, pool)))
#    define KAY_PROFILE_CONNECTED() false

#endif
