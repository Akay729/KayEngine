// SPDX-License-Identifier: MIT
// The G-buffer pass for the frames that show lightmaps: the same entry points of shaders/gbuffer.slang, which also
// write the light of the lightmaps into one more target, `indirect`. Apart, so that the frames without lightmaps
// pay nothing for them.
#define KAY_LIGHTMAPS
#include "gbuffer.slang"
