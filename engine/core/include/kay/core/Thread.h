// SPDX-License-Identifier: MIT
#pragma once

namespace kay
{
/// Names the thread that calls it, for gdb, `top -H` and Tracy: "kay-audio". Linux keeps no more than 15
/// characters, and leaves the thread without the name when it is longer.
void nameCurrentThread(const char* name);
} // namespace kay
