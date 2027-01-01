// SPDX-License-Identifier: MIT
#pragma once

// Any type with a description (kay/core/Reflection.h) to a file and back, without code of its own: in JSON,
// for what people and tools change, and in binary, for what the cooker prepares for the game.

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/io/Json.h"

namespace kay::io
{

// Brings the JSON of older versions of a type up to the one of today, a step at a time.
class Migrations
{
public:
    // Changes the object of a version into that of the next one. False, after logging why, when it cannot.
    using Step = std::function<bool(Json& object)>;

    // The step from `version` of `type` to the next. One that is there already is a programming error
    // (assert).
    void add(const TypeInfo& type, u32 version, Step step);
    // nullptr when there is none.
    [[nodiscard]] const Step* find(const TypeInfo& type, u32 version) const;

private:
    std::map<std::pair<u64, u32>, Step> m_steps; // by TypeInfo::id and version
};

// `value`, a struct whose type is `type`, as an object:
//
//     { "$type": "game.Lamp", "$version": 1, "shape": "flat", "intensity": 12.5, "color": [1, 0.5, 0] }
//
// The fields are in the order of the description. The names of the enums and the digits of the Guids are
// strings, vectors and quaternions (x, y, z, w) arrays, an optional without a value null. A struct inside it
// is an object without "$type", and with "$version" only from the second version on. An f32 is written with
// the fewest digits that read back as the same number.
[[nodiscard]] Json toJson(const TypeInfo& type, const void* value);
template <typename T>
[[nodiscard]] Json toJson(const T& value)
{
    return toJson(typeOf<T>(), &value);
}

struct JsonReadOptions
{
    // Without it, only the version of today can be read.
    const Migrations* migrations = nullptr;
    // Of the messages that say why a file cannot be read.
    LogLevel failures = LogLevel::Error;
};

// Reads what toJson writes into `value`, whose type is `type`. A field that the JSON does not have stays as
// it is; one that the type does not have is a warning, and is ignored. False, after logging why with `source`
// and the place in the file, for:
// - an object of another type, or of a version newer than the program's, or older without its migrations;
// - a field of another type, a name that an enum does not have, a number out of its range.
// Then `value` has been read in part.
[[nodiscard]] bool fromJson(const Json& json, const TypeInfo& type, void* value, std::string_view source,
                            const JsonReadOptions& options = {});
// The same into a new object: a field that the JSON does not have keeps its default.
template <typename T>
[[nodiscard]] std::optional<T> fromJson(const Json& json, std::string_view source,
                                        const JsonReadOptions& options = {})
{
    std::optional<T> value(std::in_place);
    if (!fromJson(json, typeOf<T>(), &*value, source, options))
    {
        value.reset();
    }
    return value;
}

// What changes when the binary form of a type does: the names, the types and the order of its fields, the
// values of its enums, its version, and those of the types in it. Who keeps binary files puts it among what
// they were made from.
[[nodiscard]] u64 descriptionHash(const TypeInfo& type);

// `value`, a struct whose type is `type`, as a block of bytes that is read where it is (BinaryValue). A
// header with the version and the descriptionHash of the type, then plain records: offsets from the start
// take the place of pointers, and the names of the fields are not there. Numbers are little-endian. It is
// good only for the description that wrote it: there are no migrations.
[[nodiscard]] std::vector<std::byte> toBinary(const TypeInfo& type, const void* value);
template <typename T>
[[nodiscard]] std::vector<std::byte> toBinary(const T& value)
{
    return toBinary(typeOf<T>(), &value);
}

// Where a block that toBinary has made must start in memory: a multiple of this. What new gives does.
inline constexpr usize kBinaryAlignment = 8;

// A value inside a block of toBinary, read without copying the block, which must stay alive.
//
//     const std::optional<BinaryValue> level = BinaryValue::open(bytes, typeOf<Level>(), name);
//     const BinaryValue nodes = level->field("nodes");
//     for (usize i = 0; i < nodes.size(); ++i) { use(nodes.element(i).field("name").text()); }
class BinaryValue
{
public:
    // The struct that the block holds. nullopt, after logging why with `name`, when it is not one of this
    // type and description, or something in it is wrong: every offset, size, enum and range is checked here,
    // so that whoever reads the values afterwards does not have to.
    [[nodiscard]] static std::optional<BinaryValue> open(std::span<const std::byte> block,
                                                         const TypeInfo& type, std::string_view name);

    [[nodiscard]] const TypeInfo& type() const { return *m_type; }

    // The field of a struct: one that it does not have is a programming error (assert).
    [[nodiscard]] BinaryValue field(std::string_view name) const;
    // Of a list, or of an optional, which has one element or none.
    [[nodiscard]] usize size() const;
    [[nodiscard]] BinaryValue element(usize index) const;
    // Of a string.
    [[nodiscard]] std::string_view text() const;
    // Of a list whose records are laid out as T is in memory, such as numbers, vectors, and structs of these
    // described from the first field to the last: the elements, where they are. nullopt when they are not.
    template <typename T>
        requires std::is_trivially_copyable_v<T>
    [[nodiscard]] std::optional<std::span<const T>> elements() const
    {
        const void* const first = plainElements(typeOf<T>());
        return first == nullptr ? std::nullopt
                                : std::optional(std::span(static_cast<const T*>(first), size()));
    }

    // A copy, as the program has it. `value` is an object of type(), and every described field is written.
    void copyTo(void* value) const;
    template <typename T>
    [[nodiscard]] T get() const
    {
        KAY_ASSERT(isSameType(*m_type, typeOf<T>()));
        T value{};
        copyTo(&value);
        return value;
    }

private:
    BinaryValue(std::span<const std::byte> block, const TypeInfo& type, usize offset)
        : m_block(block), m_type(&type), m_offset(offset)
    {
    }

    // The first element of a list of `element`, when the records are laid out like the type in memory.
    [[nodiscard]] const void* plainElements(const TypeInfo& element) const;

    std::span<const std::byte> m_block;
    const TypeInfo* m_type;
    usize m_offset; // of its record
};

// BinaryValue::open and a copy of all of it.
template <typename T>
[[nodiscard]] std::optional<T> fromBinary(std::span<const std::byte> block, std::string_view name)
{
    const std::optional<BinaryValue> value = BinaryValue::open(block, typeOf<T>(), name);
    return value ? std::optional(value->template get<T>()) : std::nullopt;
}

} // namespace kay::io
