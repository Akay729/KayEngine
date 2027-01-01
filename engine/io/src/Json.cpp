// SPDX-License-Identifier: MIT
#include "kay/io/Json.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <utility>

#include <yyjson.h>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"

namespace kay::io
{
namespace
{

// yyjson checks the depth as it reads, and says where it goes too deep. The conversions below, and the
// destructor of Json, call themselves once for each level.
static_assert(YYJSON_READER_DEPTH_LIMIT == Json::kMaxDepth,
              "cmake/KayDependencies.cmake and Json::kMaxDepth must agree");

struct DocumentDeleter
{
    void operator()(yyjson_doc* document) const { yyjson_doc_free(document); }
    void operator()(yyjson_mut_doc* document) const { yyjson_mut_doc_free(document); }
};

struct TextDeleter
{
    void operator()(char* text) const { std::free(text); }
};

[[nodiscard]] Json fromYyjson(yyjson_val* value)
{
    switch (yyjson_get_type(value))
    {
        case YYJSON_TYPE_BOOL:
            return Json(yyjson_get_bool(value));
        case YYJSON_TYPE_NUM:
            if (yyjson_is_sint(value))
            {
                return Json(i64{yyjson_get_sint(value)});
            }
            if (yyjson_is_uint(value) &&
                yyjson_get_uint(value) <= static_cast<u64>(std::numeric_limits<i64>::max()))
            {
                return Json(static_cast<i64>(yyjson_get_uint(value)));
            }
            return Json(f64{yyjson_get_num(value)}); // an integer beyond i64 too
        case YYJSON_TYPE_STR:
            return Json(std::string(yyjson_get_str(value), yyjson_get_len(value)));
        case YYJSON_TYPE_ARR:
        {
            Json array = Json::array();
            yyjson_arr_iter iterator = yyjson_arr_iter_with(value);
            while (yyjson_val* const element = yyjson_arr_iter_next(&iterator))
            {
                array.append(fromYyjson(element));
            }
            return array;
        }
        case YYJSON_TYPE_OBJ:
        {
            std::vector<JsonMember> members;
            members.reserve(yyjson_obj_size(value));
            yyjson_obj_iter iterator = yyjson_obj_iter_with(value);
            while (yyjson_val* const key = yyjson_obj_iter_next(&iterator))
            {
                members.push_back({std::string(yyjson_get_str(key), yyjson_get_len(key)),
                                   fromYyjson(yyjson_obj_iter_get_val(key))});
            }
            return Json::object(std::move(members));
        }
        default:
            return Json();
    }
}

[[nodiscard]] yyjson_mut_val* toYyjson(yyjson_mut_doc* document, const Json& value)
{
    switch (value.type())
    {
        case JsonType::Null:
            return yyjson_mut_null(document);
        case JsonType::Bool:
            return yyjson_mut_bool(document, *value.toBool());
        case JsonType::Integer:
            return yyjson_mut_sint(document, *value.toInteger());
        case JsonType::Real:
            return yyjson_mut_real(document, *value.toReal());
        case JsonType::String:
            // Not copied: `value` lives until the text is written.
            return yyjson_mut_strn(document, value.string()->data(), value.string()->size());
        case JsonType::Array:
        {
            yyjson_mut_val* const array = yyjson_mut_arr(document);
            for (const Json& element : value.elements())
            {
                yyjson_mut_arr_append(array, toYyjson(document, element));
            }
            return array;
        }
        case JsonType::Object:
        {
            yyjson_mut_val* const object = yyjson_mut_obj(document);
            for (const JsonMember& member : value.members())
            {
                yyjson_mut_obj_add(object, yyjson_mut_strn(document, member.name.data(), member.name.size()),
                                   toYyjson(document, member.value));
            }
            return object;
        }
    }
    return nullptr;
}

// The most numbers that toText puts on a line: a matrix.
constexpr usize kMaxShortArray = 16;

// If `text` starts with an array of at most kMaxShortArray numbers and nothing else, its length; 0 otherwise.
[[nodiscard]] usize shortArrayLength(std::string_view text)
{
    usize commas = 0;
    for (usize i = 1; i < text.size(); ++i)
    {
        const char character = text[i];
        if (character == ']')
        {
            return i + 1;
        }
        commas += character == ',' ? 1 : 0;
        const bool inNumbers = (character >= '0' && character <= '9') || character == '-' ||
                               character == '+' || character == '.' || character == 'e' || character == 'E' ||
                               character == ',' || character == ' ' || character == '\n';
        if (!inNumbers || commas >= kMaxShortArray)
        {
            return 0;
        }
    }
    return 0;
}

// yyjson gives a line to every element. A vector is easier to read, and to compare with another version of
// the file, on one: [1.0, 0.5, 0.25].
[[nodiscard]] std::string withShortArrays(std::string_view text)
{
    std::string shorter;
    shorter.reserve(text.size());
    bool inString = false;
    for (usize i = 0; i < text.size(); ++i)
    {
        const char character = text[i];
        if (inString && character == '\\')
        {
            shorter += text.substr(i, 2); // whatever is escaped does not end the string
            ++i;
            continue;
        }
        inString = inString != (character == '"');
        const usize length = !inString && character == '[' ? shortArrayLength(text.substr(i)) : 0;
        if (length == 0)
        {
            shorter += character;
            continue;
        }
        for (const char inside : text.substr(i, length))
        {
            if (inside != ' ' && inside != '\n')
            {
                shorter += inside;
                shorter += inside == ',' ? " " : "";
            }
        }
        i += length - 1;
    }
    return shorter;
}

} // namespace

std::string_view toString(JsonType type)
{
    switch (type)
    {
        case JsonType::Null:
            return "null";
        case JsonType::Bool:
            return "a bool";
        case JsonType::Integer:
            return "an integer";
        case JsonType::Real:
            return "a real";
        case JsonType::String:
            return "a string";
        case JsonType::Array:
            return "an array";
        case JsonType::Object:
            return "an object";
    }
    return "unknown";
}

Json::Json(u64 value) : m_value(static_cast<i64>(value))
{
    KAY_ASSERT_MSG(value <= static_cast<u64>(std::numeric_limits<i64>::max()),
                   "Json: {} is beyond the largest i64", value);
}

Json::Json(f32 value) : m_value(static_cast<f64>(value))
{
    if (!std::isfinite(value))
    {
        return; // toText says that JSON cannot write it
    }
    // The shortest digits that read back as this f32, then the f64 nearest to them, which yyjson writes with
    // the same digits.
    std::array<char, 32> digits{};
    const std::to_chars_result written = std::to_chars(digits.data(), digits.data() + digits.size(), value);
    f64 nearest = 0.0;
    const std::from_chars_result read = std::from_chars(digits.data(), written.ptr, nearest);
    if (written.ec == std::errc() && read.ec == std::errc())
    {
        m_value = nearest;
    }
}

Json::Json(std::string value) : m_value(std::move(value)) {}

Json::Json(std::string_view value) : m_value(std::string(value)) {}

Json::Json(const char* value) : m_value(std::string(value)) {}

Json Json::array()
{
    Json json;
    json.m_value = Array();
    return json;
}

Json Json::object()
{
    Json json;
    json.m_value = Object();
    return json;
}

Json Json::object(std::vector<JsonMember> members)
{
    Json json;
    json.m_value = std::move(members);
    return json;
}

std::optional<Json> Json::parse(std::string_view text, std::string_view source)
{
    // yyjson_read_opts changes the text only with a flag that is not used here.
    std::string_view input = text.empty() ? std::string_view("") : text;
    yyjson_read_err error{};
    const std::unique_ptr<yyjson_doc, DocumentDeleter> document(
        yyjson_read_opts(const_cast<char*>(input.data()), input.size(), YYJSON_READ_NOFLAG, nullptr, &error));
    if (!document)
    {
        usize line = 1;
        usize column = 1;
        usize character = 0;
        yyjson_locate_pos(input.data(), input.size(), error.pos, &line, &column, &character);
        logError("{}:{}:{}: {}", source, std::max<usize>(line, 1), std::max<usize>(column, 1),
                 error.msg != nullptr ? error.msg : "not JSON");
        return std::nullopt;
    }
    return fromYyjson(yyjson_doc_get_root(document.get()));
}

std::optional<std::string> Json::toText() const
{
    const std::unique_ptr<yyjson_mut_doc, DocumentDeleter> document(yyjson_mut_doc_new(nullptr));
    yyjson_mut_doc_set_root(document.get(), toYyjson(document.get(), *this));
    usize length = 0;
    yyjson_write_err error{};
    const std::unique_ptr<char, TextDeleter> text(yyjson_mut_write_opts(
        document.get(), YYJSON_WRITE_PRETTY | YYJSON_WRITE_NEWLINE_AT_END, nullptr, &length, &error));
    if (!text)
    {
        logError("Cannot write a JSON text: {}", error.msg != nullptr ? error.msg : "unknown error");
        return std::nullopt;
    }
    return withShortArrays(std::string_view(text.get(), length));
}

std::optional<bool> Json::toBool() const
{
    const bool* const value = std::get_if<bool>(&m_value);
    return value != nullptr ? std::optional(*value) : std::nullopt;
}

std::optional<i64> Json::toInteger() const
{
    const i64* const value = std::get_if<i64>(&m_value);
    return value != nullptr ? std::optional(*value) : std::nullopt;
}

std::optional<f64> Json::toReal() const
{
    if (const i64* const integer = std::get_if<i64>(&m_value))
    {
        return static_cast<f64>(*integer);
    }
    const f64* const value = std::get_if<f64>(&m_value);
    return value != nullptr ? std::optional(*value) : std::nullopt;
}

std::span<const Json> Json::elements() const
{
    const Array* const array = std::get_if<Array>(&m_value);
    return array != nullptr ? std::span<const Json>(*array) : std::span<const Json>();
}

void Json::append(Json value)
{
    Array* const array = std::get_if<Array>(&m_value);
    KAY_ASSERT_MSG(array != nullptr, "Json::append on {}", toString(type()));
    if (array != nullptr)
    {
        array->push_back(std::move(value));
    }
}

std::span<const JsonMember> Json::members() const
{
    const Object* const object = std::get_if<Object>(&m_value);
    return object != nullptr ? std::span<const JsonMember>(*object) : std::span<const JsonMember>();
}

const Json* Json::find(std::string_view name) const
{
    for (const JsonMember& member : members())
    {
        if (member.name == name)
        {
            return &member.value;
        }
    }
    return nullptr;
}

Json* Json::find(std::string_view name)
{
    return const_cast<Json*>(std::as_const(*this).find(name));
}

void Json::set(std::string_view name, Json value)
{
    Object* const object = std::get_if<Object>(&m_value);
    KAY_ASSERT_MSG(object != nullptr, "Json::set on {}", toString(type()));
    if (object == nullptr)
    {
        return;
    }
    if (Json* const member = find(name))
    {
        *member = std::move(value);
        return;
    }
    object->push_back(JsonMember{std::string(name), std::move(value)});
}

bool Json::remove(std::string_view name)
{
    Object* const object = std::get_if<Object>(&m_value);
    KAY_ASSERT_MSG(object != nullptr, "Json::remove on {}", toString(type()));
    return object != nullptr &&
           std::erase_if(*object, [name](const JsonMember& member) { return member.name == name; }) > 0;
}

bool Json::operator==(const Json& other) const
{
    return m_value == other.m_value;
}

} // namespace kay::io
