// SPDX-License-Identifier: MIT
// Private to import: stb_image_resize2 with KayEngine's configuration. Include this header, never
// stb_image_resize2.h directly: the macro below must be the same in every file.
#pragma once

#include "kay/core/Assert.h"

// Its internal checks follow the engine's assert policy.
#define STBIR_ASSERT(expression) KAY_ASSERT(expression)

#include <stb_image_resize2.h>
