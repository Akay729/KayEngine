// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/net/BitStream.h"

namespace kay::net
{

// Described values (kay/core/Reflection.h) as they travel, each with the bits it needs:
// - a whole number with a range takes the bits of its range, one without takes more the larger it is;
// - an enum and a field with choices take those of the number of their values;
// - a real takes 32 or 64 bits, or those of its steps, when its field has a FieldMeta::step;
// - a quaternion takes 38 bits, and comes back within 0.07 degrees;
// - the fields with FieldFlags::Local stay behind.
//
// Both ends must have the same description: wireHash tells.
//
// The value must be valid (findInvalid): one out of its range becomes the nearest that is not.
void writeValue(BitWriter& writer, const TypeInfo& type, const void* value, const FieldMeta& meta = {});
// What the description does not allow makes the reader fail: then `value` is not to be used. The fields that
// stay behind keep what they have.
void readValue(BitReader& reader, const TypeInfo& type, void* value, const FieldMeta& meta = {});

template <typename T>
void writeValue(BitWriter& writer, const T& value)
{
    writeValue(writer, typeOf<T>(), &value);
}
template <typename T>
void readValue(BitReader& reader, T& value)
{
    readValue(reader, typeOf<T>(), &value);
}

// The same for two programs whose values of this type travel in the same way.
[[nodiscard]] u64 wireHash(const TypeInfo& type);

} // namespace kay::net
