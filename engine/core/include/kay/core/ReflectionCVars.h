// SPDX-License-Identifier: MIT
#pragma once

#include <string_view>

#include "kay/core/CVar.h"
#include "kay/core/Reflection.h"

namespace kay
{

/// Registers a variable for each field of `object`, whose type is `type`, and of the structs in it: `prefix`
/// and the names of the fields, with dots between them ("r.exposure.mode"), or FieldMeta::variable. The
/// description, the range and the flags are those of the field. Bools, strings, enums, f32 and u32 only,
/// with a description and, for the numbers, a range or a list of choices, are variables: a field of another
/// type is a programming error (assert). `object` must outlive the variables.
void addVariables(CVarRegistry& registry, std::string_view prefix, const TypeInfo& type, void* object);

template <typename T>
void addVariables(CVarRegistry& registry, std::string_view prefix, T& object)
{
    addVariables(registry, prefix, typeOf<T>(), &object);
}

} // namespace kay
