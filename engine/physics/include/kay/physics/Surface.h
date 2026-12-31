// SPDX-License-Identifier: MIT
#pragma once

#include <string_view>

#include "kay/core/Types.h"

namespace kay::physics
{

// What something is made of, such as "wood" or "metal", for who walks on it and for what hits it. It stands
// for a name, which the content chooses (assets::Material::surface): the same number in every program, and in
// the cooked files.
enum class SurfaceId : u32
{
    None = 0, // nobody has said
};

// The one of `name`; None for an empty one.
[[nodiscard]] SurfaceId surfaceId(std::string_view name);

} // namespace kay::physics
