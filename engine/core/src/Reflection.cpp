// SPDX-License-Identifier: MIT
#include "kay/core/Reflection.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <string>
#include <utility>

#include "kay/core/Assert.h"
#include "kay/core/Log.h"

namespace kay
{
namespace
{

template <typename T>
[[nodiscard]] T load(const void* value)
{
    T loaded;
    std::memcpy(&loaded, value, sizeof(T));
    return loaded;
}

template <typename T>
void store(void* value, T stored)
{
    std::memcpy(value, &stored, sizeof(T));
}

// Writes `integer` as a T, or nothing when it does not fit.
template <typename T>
[[nodiscard]] bool storeIfItFits(void* value, i64 integer)
{
    if (!std::in_range<T>(integer))
    {
        return false;
    }
    store(value, static_cast<T>(integer));
    return true;
}

[[nodiscard]] const std::string& textAt(const void* value)
{
    return *static_cast<const std::string*>(value);
}

[[nodiscard]] f32 component(const void* vector, u32 index)
{
    return load<f32>(static_cast<const std::byte*>(vector) + usize{index} * sizeof(f32));
}

[[nodiscard]] u32 componentCount(const TypeInfo& type)
{
    return type.kind == TypeKind::Quaternion ? 4 : type.componentCount;
}

[[nodiscard]] bool equalReals(f64 a, f64 b)
{
    return a == b || (std::isnan(a) && std::isnan(b));
}

// What a field accepts: "from 0.25 to 1", "at least 0", "one of 2, 4, 8".
[[nodiscard]] std::string acceptedText(const FieldMeta& meta)
{
    if (!meta.choices.empty())
    {
        std::string text = "one of ";
        for (const u32 choice : meta.choices)
        {
            text += std::format("{}{}", choice == meta.choices.front() ? "" : ", ", choice);
        }
        return text;
    }
    if (meta.min == -std::numeric_limits<f64>::infinity())
    {
        return meta.hasRange() ? std::format("at most {}", static_cast<f32>(meta.max)) : "a finite number";
    }
    if (meta.max == std::numeric_limits<f64>::infinity())
    {
        return std::format("at least {}", static_cast<f32>(meta.min));
    }
    return std::format("from {} to {}", static_cast<f32>(meta.min), static_cast<f32>(meta.max));
}

// " is 3: it must be from 0 to 1", or empty when it is.
[[nodiscard]] std::string invalidReal(const FieldMeta& meta, f64 value, bool single)
{
    // The ends of the range as the field can hold them: 0.1 as an f32 is a little more than 0.1.
    const f64 min = single ? static_cast<f64>(static_cast<f32>(meta.min)) : meta.min;
    const f64 max = single ? static_cast<f64>(static_cast<f32>(meta.max)) : meta.max;
    if (std::isfinite(value) && value >= min && value <= max)
    {
        return {};
    }
    return single ? std::format(" is {}: it must be {}", static_cast<f32>(value), acceptedText(meta))
                  : std::format(" is {}: it must be {}", value, acceptedText(meta));
}

[[nodiscard]] std::string invalidInteger(const FieldMeta& meta, i64 value)
{
    const bool inRange = static_cast<f64>(value) >= meta.min && static_cast<f64>(value) <= meta.max;
    const bool chosen = meta.choices.empty() || std::ranges::any_of(meta.choices, [value](u32 choice)
                                                                    { return i64{choice} == value; });
    return inRange && chosen ? std::string()
                             : std::format(" is {}: it must be {}", value, acceptedText(meta));
}

// A field inside a struct, or inside the structs in it.
struct FoundField
{
    const FieldInfo* field = nullptr;
    usize offset = 0;
};

[[nodiscard]] std::optional<FoundField> findPath(const TypeInfo& type, std::string_view path)
{
    const TypeInfo* outer = &type;
    FoundField found;
    while (true)
    {
        const usize dot = path.find('.');
        found.field = findField(*outer, path.substr(0, dot));
        if (found.field == nullptr)
        {
            return std::nullopt;
        }
        found.offset += found.field->offset;
        if (dot == std::string_view::npos)
        {
            return found;
        }
        outer = &found.field->type();
        path.remove_prefix(dot + 1);
    }
}

// The name of a type for a message: "render.Light", "real", "list of real".
[[nodiscard]] std::string typeText(const TypeInfo& type)
{
    if (type.kind == TypeKind::List)
    {
        return "list of " + typeText(type.element());
    }
    if (type.kind == TypeKind::Optional)
    {
        return "optional " + typeText(type.element());
    }
    return std::string(type.name.empty() ? toString(type.kind) : type.name);
}

// The field that `path` names, when it is a `valueType`; logs otherwise.
[[nodiscard]] std::optional<FoundField> findTyped(const TypeInfo& objectType, std::string_view path,
                                                  const TypeInfo& valueType)
{
    const std::optional<FoundField> found = findPath(objectType, path);
    if (!found)
    {
        logError("Reflection: {} has no field '{}'", typeText(objectType), path);
        return std::nullopt;
    }
    if (!isSameType(found->field->type(), valueType))
    {
        logError("Reflection: '{}' of {} is a {}, not a {}", path, typeText(objectType),
                 typeText(found->field->type()), typeText(valueType));
        return std::nullopt;
    }
    return found;
}

} // namespace

std::string_view toString(TypeKind kind)
{
    switch (kind)
    {
        case TypeKind::Bool:
            return "bool";
        case TypeKind::Int:
            return "int";
        case TypeKind::UInt:
            return "uint";
        case TypeKind::Real:
            return "real";
        case TypeKind::Enum:
            return "enum";
        case TypeKind::Vector:
            return "vector";
        case TypeKind::Quaternion:
            return "quaternion";
        case TypeKind::String:
            return "string";
        case TypeKind::Guid:
            return "guid";
        case TypeKind::Struct:
            return "struct";
        case TypeKind::List:
            return "list";
        case TypeKind::Optional:
            return "optional";
    }
    KAY_UNREACHABLE();
    return "?";
}

bool isSameType(const TypeInfo& a, const TypeInfo& b)
{
    if (&a == &b)
    {
        return true;
    }
    if (a.kind != b.kind || a.size != b.size || a.id != b.id || a.componentCount != b.componentCount)
    {
        return false;
    }
    return !hasElements(a.kind) || isSameType(a.element(), b.element());
}

const FieldInfo* findField(const TypeInfo& type, std::string_view name)
{
    const auto field = std::ranges::find(type.fields, name, &FieldInfo::name);
    return field == type.fields.end() ? nullptr : &*field;
}

usize listSize(const TypeInfo& type, const void* list)
{
    KAY_ASSERT(hasElements(type.kind));
    return type.list->size(list);
}

void* listElement(const TypeInfo& type, void* list, usize index)
{
    KAY_ASSERT(index < listSize(type, list));
    return static_cast<std::byte*>(type.list->data(list)) + index * type.element().size;
}

const void* listElement(const TypeInfo& type, const void* list, usize index)
{
    // The operations are the same for a list that nobody changes: nothing is written through the pointer.
    return listElement(type, const_cast<void*>(list), index);
}

i64 integerValue(const TypeInfo& type, const void* value)
{
    // An enum is read as its bytes, with a sign when its first or last value has one.
    const bool negative =
        std::ranges::any_of(type.enumValues, [](const EnumValue& each) { return each.value < 0; });
    if (type.kind == TypeKind::Int || negative)
    {
        switch (type.size)
        {
            case 1:
                return load<i8>(value);
            case 2:
                return load<i16>(value);
            case 4:
                return load<i32>(value);
            default:
                return load<i64>(value);
        }
    }
    KAY_ASSERT(type.kind == TypeKind::UInt || type.kind == TypeKind::Enum);
    switch (type.size)
    {
        case 1:
            return load<u8>(value);
        case 2:
            return load<u16>(value);
        case 4:
            return load<u32>(value);
        default:
            break;
    }
    const u64 large = load<u64>(value);
    KAY_ASSERT_MSG(std::in_range<i64>(large), "{} is too large for a described integer", large);
    return static_cast<i64>(large);
}

bool setIntegerValue(const TypeInfo& type, void* value, i64 integer)
{
    if (type.kind == TypeKind::Enum)
    {
        if (std::ranges::find(type.enumValues, integer, &EnumValue::value) == type.enumValues.end())
        {
            return false;
        }
        // One of the values: it fits. The bytes are the same with and without a sign.
        switch (type.size)
        {
            case 1:
                store(value, static_cast<u8>(integer));
                return true;
            case 2:
                store(value, static_cast<u16>(integer));
                return true;
            case 4:
                store(value, static_cast<u32>(integer));
                return true;
            default:
                store(value, integer);
                return true;
        }
    }
    const bool isSigned = type.kind == TypeKind::Int;
    KAY_ASSERT(isSigned || type.kind == TypeKind::UInt);
    switch (type.size)
    {
        case 1:
            return isSigned ? storeIfItFits<i8>(value, integer) : storeIfItFits<u8>(value, integer);
        case 2:
            return isSigned ? storeIfItFits<i16>(value, integer) : storeIfItFits<u16>(value, integer);
        case 4:
            return isSigned ? storeIfItFits<i32>(value, integer) : storeIfItFits<u32>(value, integer);
        default:
            return isSigned ? storeIfItFits<i64>(value, integer) : storeIfItFits<u64>(value, integer);
    }
}

f64 realValue(const TypeInfo& type, const void* value)
{
    KAY_ASSERT(type.kind == TypeKind::Real);
    return type.size == sizeof(f32) ? static_cast<f64>(load<f32>(value)) : load<f64>(value);
}

void setRealValue(const TypeInfo& type, void* value, f64 real)
{
    KAY_ASSERT(type.kind == TypeKind::Real);
    if (type.size == sizeof(f32))
    {
        store(value, static_cast<f32>(real));
    }
    else
    {
        store(value, real);
    }
}

std::string_view enumName(const TypeInfo& type, const void* value)
{
    KAY_ASSERT(type.kind == TypeKind::Enum);
    const auto found = std::ranges::find(type.enumValues, integerValue(type, value), &EnumValue::value);
    return found == type.enumValues.end() ? std::string_view() : found->name;
}

bool setEnumName(const TypeInfo& type, void* value, std::string_view name)
{
    KAY_ASSERT(type.kind == TypeKind::Enum);
    const auto found = std::ranges::find(type.enumValues, name, &EnumValue::name);
    return found != type.enumValues.end() && setIntegerValue(type, value, found->value);
}

std::string findInvalid(const TypeInfo& type, const FieldMeta& meta, const void* value)
{
    switch (type.kind)
    {
        case TypeKind::Bool:
        case TypeKind::String:
        case TypeKind::Guid:
            return {};
        case TypeKind::Int:
        case TypeKind::UInt:
            return invalidInteger(meta, integerValue(type, value));
        case TypeKind::Real:
            return invalidReal(meta, realValue(type, value), type.size == sizeof(f32));
        case TypeKind::Enum:
            return enumName(type, value).empty()
                       ? std::format(" is {}: it is not a {}", integerValue(type, value), type.name)
                       : std::string();
        case TypeKind::Vector:
        case TypeKind::Quaternion:
            for (u32 i = 0; i < componentCount(type); ++i)
            {
                if (std::string invalid = invalidReal(meta, static_cast<f64>(component(value, i)), true);
                    !invalid.empty())
                {
                    return std::format(".{}{}", "xyzw"[i], invalid);
                }
            }
            return {};
        case TypeKind::Struct:
            for (const FieldInfo& field : type.fields)
            {
                if (const std::string invalid =
                        findInvalid(field.type(), field.meta, fieldAddress(field, value));
                    !invalid.empty())
                {
                    return std::format(".{}{}", field.name, invalid);
                }
            }
            return {};
        case TypeKind::List:
            for (usize i = 0; i < listSize(type, value); ++i)
            {
                if (const std::string invalid =
                        findInvalid(type.element(), meta, listElement(type, value, i));
                    !invalid.empty())
                {
                    return std::format("[{}]{}", i, invalid);
                }
            }
            return {};
        case TypeKind::Optional:
            return listSize(type, value) == 0
                       ? std::string()
                       : findInvalid(type.element(), meta, listElement(type, value, 0));
    }
    KAY_UNREACHABLE();
    return {};
}

std::string findInvalid(const TypeInfo& type, const void* value)
{
    std::string invalid = findInvalid(type, {}, value);
    if (invalid.starts_with('.'))
    {
        invalid.erase(0, 1);
    }
    return invalid;
}

bool equalValues(const TypeInfo& type, const void* a, const void* b)
{
    switch (type.kind)
    {
        case TypeKind::Bool:
        case TypeKind::Int:
        case TypeKind::UInt:
        case TypeKind::Enum:
        case TypeKind::Guid:
            return std::memcmp(a, b, type.size) == 0;
        case TypeKind::Real:
            return equalReals(realValue(type, a), realValue(type, b));
        case TypeKind::Vector:
        case TypeKind::Quaternion:
            for (u32 i = 0; i < componentCount(type); ++i)
            {
                if (!equalReals(static_cast<f64>(component(a, i)), static_cast<f64>(component(b, i))))
                {
                    return false;
                }
            }
            return true;
        case TypeKind::String:
            return textAt(a) == textAt(b);
        case TypeKind::Struct:
            return std::ranges::all_of(
                type.fields, [a, b](const FieldInfo& field)
                { return equalValues(field.type(), fieldAddress(field, a), fieldAddress(field, b)); });
        case TypeKind::List:
        case TypeKind::Optional:
            if (listSize(type, a) != listSize(type, b))
            {
                return false;
            }
            for (usize i = 0; i < listSize(type, a); ++i)
            {
                if (!equalValues(type.element(), listElement(type, a, i), listElement(type, b, i)))
                {
                    return false;
                }
            }
            return true;
    }
    KAY_UNREACHABLE();
    return false;
}

void copyValue(const TypeInfo& type, void* to, const void* from)
{
    if (to == from)
    {
        return;
    }
    switch (type.kind)
    {
        case TypeKind::Bool:
        case TypeKind::Int:
        case TypeKind::UInt:
        case TypeKind::Real:
        case TypeKind::Enum:
        case TypeKind::Vector:
        case TypeKind::Quaternion:
        case TypeKind::Guid:
            std::memcpy(to, from, type.size);
            return;
        case TypeKind::String:
            *static_cast<std::string*>(to) = textAt(from);
            return;
        case TypeKind::Struct:
            for (const FieldInfo& field : type.fields)
            {
                copyValue(field.type(), fieldAddress(field, to), fieldAddress(field, from));
            }
            return;
        case TypeKind::List:
        case TypeKind::Optional:
            type.list->resize(to, listSize(type, from));
            for (usize i = 0; i < listSize(type, from); ++i)
            {
                copyValue(type.element(), listElement(type, to, i), listElement(type, from, i));
            }
            return;
    }
    KAY_UNREACHABLE();
}

bool detail::readField(const TypeInfo& objectType, const void* object, std::string_view path,
                       const TypeInfo& valueType, void* value)
{
    const std::optional<FoundField> found = findTyped(objectType, path, valueType);
    if (!found)
    {
        return false;
    }
    copyValue(valueType, value, static_cast<const std::byte*>(object) + found->offset);
    return true;
}

bool detail::writeField(const TypeInfo& objectType, void* object, std::string_view path,
                        const TypeInfo& valueType, const void* value)
{
    const std::optional<FoundField> found = findTyped(objectType, path, valueType);
    if (!found)
    {
        return false;
    }
    if (const std::string invalid = findInvalid(valueType, found->field->meta, value); !invalid.empty())
    {
        logError("Reflection: the new value of '{}' of {} is refused: {}{}", path, typeText(objectType), path,
                 invalid);
        return false;
    }
    copyValue(valueType, static_cast<std::byte*>(object) + found->offset, value);
    return true;
}

void TypeRegistry::add(const TypeInfo& type)
{
    if (hasElements(type.kind))
    {
        add(type.element());
        return;
    }
    if (type.kind != TypeKind::Struct && type.kind != TypeKind::Enum)
    {
        return;
    }
    const auto place = std::ranges::lower_bound(m_types, type.id, {}, &TypeInfo::id);
    if (place != m_types.end() && (*place)->id == type.id)
    {
        KAY_ASSERT_MSG(*place == &type, "Two types are called {}, or have its id", type.name);
        return;
    }
    m_types.insert(place, &type);
    for (const FieldInfo& field : type.fields)
    {
        add(field.type());
    }
}

const TypeInfo* TypeRegistry::find(u64 id) const
{
    const auto place = std::ranges::lower_bound(m_types, id, {}, &TypeInfo::id);
    return place != m_types.end() && (*place)->id == id ? *place : nullptr;
}

} // namespace kay
