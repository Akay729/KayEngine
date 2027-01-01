// SPDX-License-Identifier: MIT
#pragma once

#include <concepts>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "kay/core/Types.h"

namespace kay::io
{

struct JsonMember;

enum class JsonType : u8
{
    Null,
    Bool,
    Integer, // a number written without a fraction or an exponent
    Real,
    String,
    Array,
    Object,
};

// "null", "a bool", "an integer", ...: for messages.
[[nodiscard]] std::string_view toString(JsonType type);

// A JSON value: one of the types above, arrays and objects with what they hold. An object keeps its members
// in the order they were added or read in, so a file that is read and written again keeps its order.
//
//     Json level = Json::object();
//     level.set("name", "hangar");
//     level.set("rooms", 4);
//     std::optional<std::string> text = level.toText();
//
//     std::optional<Json> read = Json::parse(*text, "hangar.json");
//     if (const Json* rooms = read->find("rooms")) { count = rooms->toInteger().value_or(1); }
//
// Reading a value as another type is not an error: the function gives nullopt or nullptr.
class Json
{
public:
    // The deepest nesting that parse accepts.
    static constexpr u32 kMaxDepth = 100;

    Json() = default; // null
    // Constrained, so that nothing becomes a bool or a number by itself (a pointer would become `true`).
    template <std::same_as<bool> Bool>
    Json(Bool value) : m_value(value)
    {
    }
    template <std::integral Integer>
        requires(!std::same_as<Integer, bool> && sizeof(Integer) < sizeof(i64))
    Json(Integer value) : m_value(static_cast<i64>(value))
    {
    }
    Json(i64 value) : m_value(value) {}
    // At most the largest i64 (assert): JSON has no limit, but most programs read no more than that.
    Json(u64 value);
    // Not infinite and not a NaN, which JSON cannot write: toText would fail.
    Json(f64 value) : m_value(value) {}
    // Written with the digits that tell this f32 from the others: 0.7, not 0.699999988079071.
    Json(f32 value);
    Json(std::string value);
    Json(std::string_view value);
    Json(const char* value);
    [[nodiscard]] static Json array();
    [[nodiscard]] static Json object();
    // With these members, whose names should differ: faster than `set`, which looks for each name.
    [[nodiscard]] static Json object(std::vector<JsonMember> members);

    // Reads a whole JSON text, in UTF-8, without extensions: no comments, no commas at the end. On failure
    // logs an Error with `source`, the name of the file, the line and the column, and returns nullopt.
    [[nodiscard]] static std::optional<Json> parse(std::string_view text, std::string_view source);
    // The value as a text for people to read, indented by 4 spaces, with a newline at the end. An array
    // of up to 16 numbers, such as a vector, is on one line. nullopt (logged) for what JSON cannot write: a
    // string that is not UTF-8, an infinite number, a NaN.
    [[nodiscard]] std::optional<std::string> toText() const;

    [[nodiscard]] JsonType type() const { return static_cast<JsonType>(m_value.index()); }
    [[nodiscard]] bool isNull() const { return type() == JsonType::Null; }
    [[nodiscard]] bool isArray() const { return type() == JsonType::Array; }
    [[nodiscard]] bool isObject() const { return type() == JsonType::Object; }
    [[nodiscard]] std::optional<bool> toBool() const;
    [[nodiscard]] std::optional<i64> toInteger() const;
    // An integer too, as the nearest real.
    [[nodiscard]] std::optional<f64> toReal() const;
    // nullptr when it is not a string.
    [[nodiscard]] const std::string* string() const { return std::get_if<std::string>(&m_value); }

    // The elements of an array; empty for the other types.
    [[nodiscard]] std::span<const Json> elements() const;
    // Adds an element to an array (assert).
    void append(Json value);

    // The members of an object; empty for the other types.
    [[nodiscard]] std::span<const JsonMember> members() const;
    // The member with this name, the first one if the text had more; nullptr without it, or if this is not an
    // object.
    [[nodiscard]] const Json* find(std::string_view name) const;
    [[nodiscard]] Json* find(std::string_view name);
    // Changes a member of an object (assert), or adds it at the end.
    void set(std::string_view name, Json value);
    // Takes a member out of an object (assert); true if it was there.
    bool remove(std::string_view name);

    // The same type and the same value; objects also need the same order.
    [[nodiscard]] bool operator==(const Json& other) const;

private:
    using Array = std::vector<Json>;
    using Object = std::vector<JsonMember>;

    // In the order of JsonType.
    std::variant<std::monostate, bool, i64, f64, std::string, Array, Object> m_value;
};

// A member of a JSON object.
struct JsonMember
{
    std::string name;
    Json value;

    [[nodiscard]] bool operator==(const JsonMember& other) const = default;
};

} // namespace kay::io
