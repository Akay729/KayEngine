// SPDX-License-Identifier: MIT
// Private to assets: stb_image with KayEngine's configuration. Include this header, never stb_image.h
// directly: the macros below must be the same in every file, StbImage.cpp included.
#pragma once

#include "kay/core/Assert.h"

// Decoding from memory only: files are read by kay::readBinaryFile.
#define STBI_NO_STDIO
// The image formats of glTF 2.0. Fewer decoders also mean less code exposed to malformed files.
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
// stb_image's internal checks follow the engine's assert policy.
#define STBI_ASSERT(expression) KAY_ASSERT(expression)

#include <stb_image.h>
