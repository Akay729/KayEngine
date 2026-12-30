// SPDX-License-Identifier: MIT
// Tests for kay/core/Profile.h: the macros compile and run in both kinds of build. Without Tracy they do
// nothing; with Tracy (the profile preset) the client collects nothing until a profiler connects.

#include <string>
#include <thread>

#include <doctest/doctest.h>

#include "kay/core/Profile.h"

TEST_CASE("core::Profile: the macros run without a profiler")
{
    KAY_PROFILE_ZONE("Test zone");
    int count = 0;
    {
        KAY_PROFILE_ZONE("Nested test zone");
        ++count;
    }
    const std::string name = "Dynamic test zone";
    KAY_PROFILE_ZONE_DYNAMIC(name);
    // A name built for the zone: the temporary lives until Tracy has copied it.
    KAY_PROFILE_ZONE_DYNAMIC(name + " (built)");
    // Only a thread of the test is named: the name of the main thread is the process's.
    std::thread worker(
        [&count]
        {
            KAY_PROFILE_THREAD("kay-test");
            ++count;
        });
    worker.join();
    constexpr const char* kPool = "Test pool";
    KAY_PROFILE_ALLOCATION(&count, sizeof(count), kPool);
    KAY_PROFILE_FREE(&count, kPool);
    KAY_PROFILE_FRAME();
    CHECK(count == 2);
#if KAY_TRACY_ENABLED
    CHECK(kay::kProfilerEnabled);
    // Whether a profiler is connected depends on the machine, not on the code: a capture waiting on Tracy's
    // port connects to any program with Tracy. Here the macro only has to compile and run.
    static_cast<void>(KAY_PROFILE_CONNECTED());
#else
    CHECK_FALSE(kay::kProfilerEnabled);
    CHECK_FALSE(KAY_PROFILE_CONNECTED());
#endif
}
