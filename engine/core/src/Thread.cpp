// SPDX-License-Identifier: MIT
#include "kay/core/Thread.h"

#if defined(__linux__)
#    include <pthread.h>
#endif

#include "kay/core/Profile.h"

namespace kay
{
void nameCurrentThread(const char* name)
{
#if defined(__linux__)
    pthread_setname_np(pthread_self(), name);
#endif // Windows (M18.2): SetThreadDescription
    KAY_PROFILE_THREAD(name);
}
} // namespace kay
