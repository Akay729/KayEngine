// SPDX-License-Identifier: MIT
// The lightmaps of a level, from the files of kay-cook to the GPU.
#pragma once

#include <string_view>

#include "kay/core/Guid.h"

namespace kay::io
{
class AsyncReader;
class FileSystem;
} // namespace kay::io

namespace kay::render
{
class GpuLightmaps;
} // namespace kay::render

namespace kay::game
{

// Opens the lightmaps of the level whose Guid is `level`, in `folder`, such as "content:/.cooked", and asks
// `reader` for their images, which go to `lightmaps` as they arrive: it starts using them in one of the next
// updates (GpuLightmaps::update). Those of the level before stay until then; a level that has never been
// through kay-bake has none, and takes them away. `lightmaps` must outlive the requests. False, after logging
// why, when they cannot be opened: then nothing changes.
bool streamLightmaps(io::AsyncReader& reader, const io::FileSystem& files, std::string_view folder,
                     const Guid& level, render::GpuLightmaps& lightmaps);

// The same, and waits: when it returns they are in use. Not between Device::beginFrame and endFrame. False,
// after logging why, when something cannot be read or has no room on the GPU.
bool loadLightmaps(const io::FileSystem& files, std::string_view folder, const Guid& level,
                   render::GpuLightmaps& lightmaps);

} // namespace kay::game
