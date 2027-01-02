// SPDX-License-Identifier: MIT
/// The description of a type: its fields, with their names, types, ranges and units, declared once. Whoever
/// has the description reads and writes the fields by name, without knowing the type: the files
/// (io/Serialize.h), the variables of the console (ReflectionCVars.h), the inspector of the editor.
///
/// A type is described outside of it, so that whoever does not need the description does not pay for it:
///
///     // Reflection.h of the module
///     KAY_DESCRIBED(Lamp);
///     KAY_DESCRIBED(LampShape);
///
///     // Reflection.cpp, in the namespace of the type
///     KAY_REFLECT_ENUM(LampShape, "game.LampShape", KAY_ENUM_VALUE(Round, "round"),
///                      KAY_ENUM_VALUE(Flat, "flat"))
///     KAY_REFLECT(Lamp, "game.Lamp", 1,
///                 KAY_FIELD(shape, .description = "What it looks like"),
///                 KAY_FIELD(intensity, .description = "How bright it is", .unit = "cd", .min = 0.0))
///
///     Lamp lamp;
///     writeField(lamp, "intensity", 12.0f); // false, logged, below 0
///     readField<f32>(lamp, "intensity");    // 12
///
/// A field can be a bool, an integer, an f32 or an f64, an enum or a struct with a description, a string, a
/// Guid, an array of 2, 3 or 4 f32, a vector or a quaternion of kay::math (kay/math/Reflection.h), or a
/// std::vector or a std::optional of these. The descriptions are constants, made by the compiler: a program
/// that never asks for one does nothing for it.
#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "kay/core/Guid.h"
#include "kay/core/Types.h"

namespace kay
{

struct TypeInfo;

/// What a type is, for whoever handles a value without knowing its type.
enum class TypeKind : u8
{
    Bool,
    Int,        // with a sign, of TypeInfo::size bytes
    UInt,       // without a sign
    Real,       // f32 or f64
    Enum,       // TypeInfo::enumValues
    Vector,     // TypeInfo::componentCount f32, one after the other
    Quaternion, // four f32: x, y, z, w
    String,     // std::string
    Guid,
    Struct,   // TypeInfo::fields
    List,     // a std::vector of TypeInfo::element
    Optional, // a std::optional of it: handled as a list of none or one
};

/// "bool", "int", "uint", "real", "enum", "vector", "quaternion", "string", "guid", "struct", "list",
/// "optional".
[[nodiscard]] std::string_view toString(TypeKind kind);

/// What a number or a vector stands for, for whoever shows it.
enum class FieldHint : u8
{
    None,
    Color, // linear RGB, 1 being white
    Angle, // in radians: people read degrees
};

/// What the program does with a field, besides reading and writing it. Combine them with |.
enum class FieldFlags : u8
{
    None = 0,
    Saved = 1 << 0,       // a choice of the user, remembered from a run to the next (CVarFlags::Saved)
    Development = 1 << 1, // for who makes the game (CVarFlags::Development)
    // Left out of the files while it has the value of a new object: what most objects leave as it is, and
    // would only make the file longer. Changing that value changes the objects of the files of before.
    OmitDefault = 1 << 2,
    /// Of this computer alone: who shares the value with other computers leaves it out (net::writeValue).
    Local = 1 << 3,
};

[[nodiscard]] constexpr FieldFlags operator|(FieldFlags a, FieldFlags b)
{
    return static_cast<FieldFlags>(static_cast<u8>(a) | static_cast<u8>(b));
}

[[nodiscard]] constexpr bool hasFlag(FieldFlags flags, FieldFlags wanted)
{
    return (static_cast<u8>(flags) & static_cast<u8>(wanted)) == static_cast<u8>(wanted);
}

/// What there is to say of a field besides its name and its type. All of it is optional.
struct FieldMeta
{
    /// One sentence, without the period.
    std::string_view description = {};
    /// "m", "cd", "s"...
    std::string_view unit = {};
    /// The values a number can have, ends included; of every component for a vector, of every element for a
    /// list of numbers.
    f64 min = -std::numeric_limits<f64>::infinity();
    f64 max = std::numeric_limits<f64>::infinity();
    /// How precise a real, or a vector of them, is for the other computers of a session: it travels as a
    /// whole number of steps of this size, such as 0.001 for a millimeter. 0: with all of its bits.
    f64 step = 0.0;
    /// The only values an unsigned integer can have, in ascending order; empty: all those in the range.
    std::span<const u32> choices = {};
    FieldHint hint = FieldHint::None;
    FieldFlags flags = FieldFlags::None;
    /// The name of the variable of the console, when it is not that of the field after those of the structs
    /// it is in (addVariables).
    std::string_view variable = {};

    [[nodiscard]] constexpr bool hasRange() const
    {
        return min != -std::numeric_limits<f64>::infinity() || max != std::numeric_limits<f64>::infinity();
    }
};

struct FieldInfo
{
    /// In files and for the user: letters, digits and '_'.
    std::string_view name;
    /// The type, as a function: a struct can hold a list of itself.
    const TypeInfo& (*type)() = nullptr;
    /// Bytes from the start of the struct.
    usize offset = 0;
    FieldMeta meta = {};
};

struct EnumValue
{
    std::string_view name;
    i64 value = 0;
};

/// How to handle a std::vector, or a std::optional, without knowing what it holds.
struct ListOperations
{
    usize (*size)(const void* list) = nullptr;
    /// The new elements have their default value. A std::optional has one at most.
    void (*resize)(void* list, usize size) = nullptr;
    /// The first element; the others follow, TypeInfo::size of the element apart.
    void* (*data)(void* list) = nullptr;
};

/// The description of a type: plain constants, which a later C++ will be able to make on its own.
struct TypeInfo
{
    /// Of a struct or an enum: the one that files keep, whatever its name in C++ becomes. "render.Light".
    std::string_view name;
    /// typeId(name): the same in every program and on every system.
    u64 id = 0;
    TypeKind kind = TypeKind::Struct;
    /// Of a struct: raised when the files of before would be read wrong (io/Serialize.h).
    u32 version = 1;
    usize size = 0;
    usize alignment = 0;
    /// Of a vector.
    u32 componentCount = 0;
    std::span<const FieldInfo> fields = {};
    /// Of a struct: a new one, which nobody changes.
    const void* (*newObject)() = nullptr;
    std::span<const EnumValue> enumValues = {};
    /// Of a list or an optional: what it holds.
    const TypeInfo& (*element)() = nullptr;
    const ListOperations* list = nullptr;
};

/// The hash of a name (FNV-1a), computed by the compiler where the name is a constant.
[[nodiscard]] constexpr u64 typeId(std::string_view name)
{
    u64 hash = 0xcbf2'9ce4'8422'2325u;
    for (const char character : name)
    {
        hash ^= static_cast<u8>(character);
        hash *= 0x0000'0100'0000'01b3u;
    }
    return hash;
}

/// Stands for a type in the arguments of describeType, which finds it by the namespace of the type.
template <typename T>
struct TypeTag
{
};

/// The description of T, one of those a field can have.
template <typename T>
[[nodiscard]] const TypeInfo& typeOf();

namespace detail
{

template <typename T>
[[nodiscard]] constexpr TypeInfo plainType(TypeKind kind, u32 componentCount = 0)
{
    return {.name = {},
            .id = 0,
            .kind = kind,
            .version = 1,
            .size = sizeof(T),
            .alignment = alignof(T),
            .componentCount = componentCount,
            .fields = {},
            .newObject = nullptr,
            .enumValues = {},
            .element = nullptr,
            .list = nullptr};
}

template <typename T, TypeKind kKind, u32 kComponentCount = 0>
inline constexpr TypeInfo kPlainType = plainType<T>(kKind, kComponentCount);

template <typename Element>
inline constexpr ListOperations kListOperations = {
    .size = [](const void* list) { return static_cast<const std::vector<Element>*>(list)->size(); },
    .resize = [](void* list, usize size) { static_cast<std::vector<Element>*>(list)->resize(size); },
    .data = [](void* list) -> void* { return static_cast<std::vector<Element>*>(list)->data(); }};

template <typename Element>
inline constexpr ListOperations kOptionalOperations = {
    .size = [](const void* list) -> usize
    { return static_cast<const std::optional<Element>*>(list)->has_value() ? 1 : 0; },
    .resize =
        [](void* list, usize size)
    {
        auto& optional = *static_cast<std::optional<Element>*>(list);
        if (size == 0)
        {
            optional.reset();
        }
        else if (!optional)
        {
            optional.emplace();
        }
    },
    .data = [](void* list) -> void* { return &**static_cast<std::optional<Element>*>(list); }};

template <typename Element>
[[nodiscard]] constexpr TypeInfo listType()
{
    static_assert(!std::is_same_v<Element, bool>, "A std::vector<bool> has no elements to point to");
    TypeInfo info = plainType<std::vector<Element>>(TypeKind::List);
    info.element = &typeOf<Element>;
    info.list = &kListOperations<Element>;
    return info;
}

template <typename Element>
[[nodiscard]] constexpr TypeInfo optionalType()
{
    TypeInfo info = plainType<std::optional<Element>>(TypeKind::Optional);
    info.element = &typeOf<Element>;
    info.list = &kOptionalOperations<Element>;
    return info;
}

template <typename Element>
inline constexpr TypeInfo kListType = listType<Element>();
template <typename Element>
inline constexpr TypeInfo kOptionalType = optionalType<Element>();

template <typename T>
struct ListElement
{
    using Type = void;
};
template <typename T>
struct ListElement<std::vector<T>>
{
    using Type = T;
};

template <typename T>
struct OptionalElement
{
    using Type = void;
};
template <typename T>
struct OptionalElement<std::optional<T>>
{
    using Type = T;
};

template <typename T>
[[nodiscard]] const void* newObject()
{
    static const T object{};
    return &object;
}

/// How many f32 a std::array has; 0 for the other types.
template <typename T>
inline constexpr u32 kArraySize = 0;
template <usize kCount>
inline constexpr u32 kArraySize<std::array<f32, kCount>> = static_cast<u32>(kCount);

/// Never defined: a description that is wrong calls it, and does not compile. The message is in the call.
void wrongDescription(const char* reason);

[[nodiscard]] constexpr bool isFieldName(std::string_view name)
{
    for (const char character : name)
    {
        if (!((character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
              (character >= '0' && character <= '9') || character == '_'))
        {
            return false;
        }
    }
    return !name.empty();
}

template <typename T>
[[nodiscard]] consteval TypeInfo structType(std::string_view name, u32 version,
                                            std::span<const FieldInfo> fields)
{
    static_assert(std::is_class_v<T> && std::is_default_constructible_v<T>);
    if (name.empty() || version == 0)
    {
        wrongDescription("a type needs a name and a version from 1");
    }
    for (usize i = 0; i < fields.size(); ++i)
    {
        const FieldInfo& field = fields[i];
        if (!isFieldName(field.name))
        {
            wrongDescription("a field has letters, digits and '_' in its name");
        }
        if (!(field.meta.min <= field.meta.max))
        {
            wrongDescription("the range of a field ends before it begins");
        }
        for (usize other = 0; other < i; ++other)
        {
            if (fields[other].name == field.name)
            {
                wrongDescription("two fields have the same name");
            }
        }
    }
    TypeInfo info = plainType<T>(TypeKind::Struct);
    info.name = name;
    info.id = typeId(name);
    info.version = version;
    info.fields = fields;
    info.newObject = &newObject<T>;
    return info;
}

template <typename T>
[[nodiscard]] consteval TypeInfo enumType(std::string_view name, std::span<const EnumValue> values)
{
    static_assert(std::is_enum_v<T>);
    if (name.empty() || values.empty())
    {
        wrongDescription("an enum needs a name and its values");
    }
    for (usize i = 0; i < values.size(); ++i)
    {
        for (usize other = 0; other < i; ++other)
        {
            if (values[other].name == values[i].name || values[other].value == values[i].value)
            {
                wrongDescription("two values of an enum are the same");
            }
        }
    }
    TypeInfo info = plainType<T>(TypeKind::Enum);
    info.name = name;
    info.id = typeId(name);
    info.enumValues = values;
    return info;
}

template <typename T>
[[nodiscard]] consteval FieldInfo makeField(std::string_view name, usize offset, const FieldMeta& meta)
{
    if (!meta.choices.empty() && !std::is_unsigned_v<T>)
    {
        wrongDescription("only an unsigned integer has choices");
    }
    return {.name = name, .type = &typeOf<T>, .offset = offset, .meta = meta};
}

[[nodiscard]] bool readField(const TypeInfo& objectType, const void* object, std::string_view path,
                             const TypeInfo& valueType, void* value);
[[nodiscard]] bool writeField(const TypeInfo& objectType, void* object, std::string_view path,
                              const TypeInfo& valueType, const void* value);

} // namespace detail

template <typename T>
const TypeInfo& typeOf()
{
    using detail::kPlainType;
    if constexpr (std::same_as<T, bool>)
    {
        return kPlainType<T, TypeKind::Bool>;
    }
    else if constexpr (std::signed_integral<T>)
    {
        return kPlainType<T, TypeKind::Int>;
    }
    else if constexpr (std::unsigned_integral<T>)
    {
        return kPlainType<T, TypeKind::UInt>;
    }
    else if constexpr (std::same_as<T, f32> || std::same_as<T, f64>)
    {
        return kPlainType<T, TypeKind::Real>;
    }
    else if constexpr (std::same_as<T, std::string>)
    {
        return kPlainType<T, TypeKind::String>;
    }
    else if constexpr (std::same_as<T, Guid>)
    {
        return kPlainType<T, TypeKind::Guid>;
    }
    else if constexpr (detail::kArraySize<T> != 0)
    {
        static_assert(detail::kArraySize<T> >= 2 && detail::kArraySize<T> <= 4);
        return kPlainType<T, TypeKind::Vector, detail::kArraySize<T>>;
    }
    else if constexpr (!std::is_void_v<typename detail::ListElement<T>::Type>)
    {
        return detail::kListType<typename detail::ListElement<T>::Type>;
    }
    else if constexpr (!std::is_void_v<typename detail::OptionalElement<T>::Type>)
    {
        return detail::kOptionalType<typename detail::OptionalElement<T>::Type>;
    }
    else
    {
        // KAY_DESCRIBED declares it. Without it: the type has no description, or its header is not included.
        return describeType(TypeTag<T>{});
    }
}

/// The same type: that of a list, or of an optional, goes with that of its elements.
[[nodiscard]] bool isSameType(const TypeInfo& a, const TypeInfo& b);

/// The field called `name`, or nullptr.
[[nodiscard]] const FieldInfo* findField(const TypeInfo& type, std::string_view name);
/// Where a field is in the object, whose type is the one the field is of.
[[nodiscard]] inline void* fieldAddress(const FieldInfo& field, void* object)
{
    return static_cast<std::byte*>(object) + field.offset;
}
[[nodiscard]] inline const void* fieldAddress(const FieldInfo& field, const void* object)
{
    return static_cast<const std::byte*>(object) + field.offset;
}

/// True for what the functions below handle: a list, and an optional, which has one element or none.
[[nodiscard]] constexpr bool hasElements(TypeKind kind)
{
    return kind == TypeKind::List || kind == TypeKind::Optional;
}
/// The elements of a list, whose type is `type`.
[[nodiscard]] usize listSize(const TypeInfo& type, const void* list);
[[nodiscard]] void* listElement(const TypeInfo& type, void* list, usize index);
[[nodiscard]] const void* listElement(const TypeInfo& type, const void* list, usize index);

/// The value of an Int, a UInt or an Enum. A u64 beyond the largest i64 is a programming error (assert).
[[nodiscard]] i64 integerValue(const TypeInfo& type, const void* value);
/// False, and nothing changes, when the type cannot hold `integer`, or it is not one of the values of the
/// enum.
[[nodiscard]] bool setIntegerValue(const TypeInfo& type, void* value, i64 integer);
/// The value of a Real.
[[nodiscard]] f64 realValue(const TypeInfo& type, const void* value);
void setRealValue(const TypeInfo& type, void* value, f64 real);

/// The name of the value of an Enum; empty for a value that has none.
[[nodiscard]] std::string_view enumName(const TypeInfo& type, const void* value);
/// False, and nothing changes, for a name that no value has.
[[nodiscard]] bool setEnumName(const TypeInfo& type, void* value, std::string_view name);

template <typename Enum>
    requires std::is_enum_v<Enum>
[[nodiscard]] std::string_view enumToText(Enum value)
{
    return enumName(typeOf<Enum>(), &value);
}
template <typename Enum>
    requires std::is_enum_v<Enum>
[[nodiscard]] std::optional<Enum> enumFromText(std::string_view name)
{
    Enum value{};
    return setEnumName(typeOf<Enum>(), &value, name) ? std::optional(value) : std::nullopt;
}

/// Why a value of `type` does not go with what `meta` says of it, going through its fields and its elements:
/// "lights[2].intensity is -1: it must be at least 0". Empty when it does. A number that is not finite never
/// does.
[[nodiscard]] std::string findInvalid(const TypeInfo& type, const FieldMeta& meta, const void* value);
/// The same for a value on its own.
[[nodiscard]] std::string findInvalid(const TypeInfo& type, const void* value);

/// Field by field, element by element; a NaN is equal to itself.
[[nodiscard]] bool equalValues(const TypeInfo& type, const void* a, const void* b);
void copyValue(const TypeInfo& type, void* to, const void* from);

/// The value of a field: `path` is its name, or, for one inside another struct, the names from the outside
/// in: "exposure.mode". nullopt, logged, when there is none, or it is not a Value.
template <typename Value, typename Object>
[[nodiscard]] std::optional<Value> readField(const Object& object, std::string_view path)
{
    Value value{};
    return detail::readField(typeOf<Object>(), &object, path, typeOf<Value>(), &value) ? std::optional(value)
                                                                                       : std::nullopt;
}
/// False, logged, when there is no such field, or it is not a Value, or the value is out of its range: the
/// field stays as it was. Whoever takes a value from the user brings it into the range first.
template <typename Value, typename Object>
bool writeField(Object& object, std::string_view path, const Value& value)
{
    return detail::writeField(typeOf<Object>(), &object, path, typeOf<Value>(), &value);
}

/// The types that a program finds by name, or by id: those that a file names. The program owns it, and adds
/// what it knows at the start: there is no list of all the types.
class TypeRegistry
{
public:
    /// Adds a struct or an enum, and those that it holds. One that is there already is ignored; two types
    /// with the same name, or the same id, are a programming error (assert), and the first stays.
    void add(const TypeInfo& type);
    template <typename T>
    void add()
    {
        add(typeOf<T>());
    }

    [[nodiscard]] const TypeInfo* find(std::string_view name) const { return find(typeId(name)); }
    [[nodiscard]] const TypeInfo* find(u64 id) const;
    /// In order of id.
    [[nodiscard]] std::span<const TypeInfo* const> types() const { return m_types; }

private:
    std::vector<const TypeInfo*> m_types;
};

} // namespace kay

/// Says that the .cpp of the module describes `Type`: in the namespace of the type.
#define KAY_DESCRIBED(Type) [[nodiscard]] const ::kay::TypeInfo& describeType(::kay::TypeTag<Type>)

/// Describes a struct: the name that files keep, the version, and a KAY_FIELD for each of its fields that
/// others may see, in the order in which they are written and shown. In the namespace of the type, in a .cpp.
#define KAY_REFLECT(Type, typeName, typeVersion, ...)                                                        \
    const ::kay::TypeInfo& describeType(::kay::TypeTag<Type>)                                                \
    {                                                                                                        \
        using Self = Type;                                                                                   \
        static constexpr ::kay::FieldInfo kFields[] = {__VA_ARGS__};                                         \
        static constexpr ::kay::TypeInfo kInfo =                                                             \
            ::kay::detail::structType<Self>(typeName, typeVersion, kFields);                                 \
        return kInfo;                                                                                        \
    }

/// A struct without fields, such as an event that says all with its name.
#define KAY_REFLECT_EMPTY(Type, typeName, typeVersion)                                                       \
    const ::kay::TypeInfo& describeType(::kay::TypeTag<Type>)                                                \
    {                                                                                                        \
        static constexpr ::kay::TypeInfo kInfo = ::kay::detail::structType<Type>(typeName, typeVersion, {}); \
        return kInfo;                                                                                        \
    }

/// A field of the struct that KAY_REFLECT describes, then what there is to say of it, as in FieldMeta:
/// KAY_FIELD(range, .unit = "m", .min = 0.0).
#define KAY_FIELD(member, ...) KAY_FIELD_NAMED(#member, member __VA_OPT__(, ) __VA_ARGS__)
/// The same for a member that files and users know by another name.
#define KAY_FIELD_NAMED(fieldName, member, ...)                                                              \
    ::kay::detail::makeField<decltype(Self::member)>(fieldName, offsetof(Self, member),                      \
                                                     ::kay::FieldMeta{__VA_ARGS__})

/// Describes an enum: the name that files keep, and a KAY_ENUM_VALUE for each of its values.
#define KAY_REFLECT_ENUM(Type, typeName, ...)                                                                \
    const ::kay::TypeInfo& describeType(::kay::TypeTag<Type>)                                                \
    {                                                                                                        \
        using Self = Type;                                                                                   \
        static constexpr ::kay::EnumValue kValues[] = {__VA_ARGS__};                                         \
        static constexpr ::kay::TypeInfo kInfo = ::kay::detail::enumType<Self>(typeName, kValues);           \
        return kInfo;                                                                                        \
    }

/// A value of the enum that KAY_REFLECT_ENUM describes, and the name that files keep for it.
#define KAY_ENUM_VALUE(enumerator, valueName)                                                                \
    ::kay::EnumValue                                                                                         \
    {                                                                                                        \
        valueName, static_cast<::kay::i64>(Self::enumerator)                                                 \
    }
