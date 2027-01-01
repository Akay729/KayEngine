// SPDX-License-Identifier: MIT
// The JSON half of kay/io/Serialize.h; the binary one is in SerializeBinary.cpp.
#include "kay/io/Serialize.h"

#include <format>
#include <string>

#include "kay/core/Guid.h"

namespace kay::io
{
namespace
{

constexpr std::string_view kTypeKey = "$type";
constexpr std::string_view kVersionKey = "$version";

[[nodiscard]] f32 component(const void* vector, u32 index)
{
    return static_cast<const f32*>(vector)[index];
}

[[nodiscard]] u32 componentCount(const TypeInfo& type)
{
    return type.kind == TypeKind::Quaternion ? 4 : type.componentCount;
}

[[nodiscard]] Json valueToJson(const TypeInfo& type, const void* value);

// Adds the fields of a struct to `object`.
void addFields(Json& object, const TypeInfo& type, const void* value)
{
    const void* const unchanged = type.newObject();
    for (const FieldInfo& field : type.fields)
    {
        const TypeInfo& fieldType = field.type();
        const void* const address = fieldAddress(field, value);
        if (!hasFlag(field.meta.flags, FieldFlags::OmitDefault) ||
            !equalValues(fieldType, address, fieldAddress(field, unchanged)))
        {
            object.set(field.name, valueToJson(fieldType, address));
        }
    }
}

Json valueToJson(const TypeInfo& type, const void* value)
{
    switch (type.kind)
    {
        case TypeKind::Bool:
            return Json(*static_cast<const bool*>(value));
        case TypeKind::Int:
        case TypeKind::UInt:
            return Json(integerValue(type, value));
        case TypeKind::Real:
            return type.size == sizeof(f32) ? Json(*static_cast<const f32*>(value))
                                            : Json(*static_cast<const f64*>(value));
        case TypeKind::Enum:
        {
            const std::string_view name = enumName(type, value);
            KAY_ASSERT_MSG(!name.empty(), "A {} has a value without a name", type.name);
            return Json(name);
        }
        case TypeKind::Vector:
        case TypeKind::Quaternion:
        {
            Json array = Json::array();
            for (u32 i = 0; i < componentCount(type); ++i)
            {
                array.append(Json(component(value, i)));
            }
            return array;
        }
        case TypeKind::String:
            return Json(*static_cast<const std::string*>(value));
        case TypeKind::Guid:
        {
            // No name is an empty text: guidFromText does not take the zeros.
            const Guid& guid = *static_cast<const Guid*>(value);
            return Json(guid.isValid() ? toString(guid) : std::string());
        }
        case TypeKind::Struct:
        {
            Json object = Json::object();
            if (type.version > 1)
            {
                object.set(kVersionKey, Json(type.version));
            }
            addFields(object, type, value);
            return object;
        }
        case TypeKind::List:
        {
            Json array = Json::array();
            for (usize i = 0; i < listSize(type, value); ++i)
            {
                array.append(valueToJson(type.element(), listElement(type, value, i)));
            }
            return array;
        }
        case TypeKind::Optional:
            return listSize(type, value) == 0 ? Json()
                                              : valueToJson(type.element(), listElement(type, value, 0));
    }
    KAY_UNREACHABLE();
    return {};
}

// Reads a file: knows where it is in it, to say what is wrong.
class Reader
{
public:
    Reader(std::string_view source, const JsonReadOptions& options) : m_source(source), m_options(options) {}

    [[nodiscard]] bool readRoot(const Json& json, const TypeInfo& type, void* value)
    {
        const Json* const name = json.find(kTypeKey);
        if (name == nullptr || name->string() == nullptr)
        {
            return fail("it does not say what it is: there is no \"{}\"", kTypeKey);
        }
        if (*name->string() != type.name)
        {
            return fail("it is a {}, not a {}", *name->string(), type.name);
        }
        if (json.find(kVersionKey) == nullptr)
        {
            return fail("it does not say its version: there is no \"{}\"", kVersionKey);
        }
        return readStruct(json, type, value);
    }

private:
    template <typename... Args>
    [[nodiscard]] bool fail(std::format_string<Args...> format, Args&&... args)
    {
        const std::string why = std::format(format, std::forward<Args>(args)...);
        const std::string message = m_path.empty()
                                        ? std::format("Cannot read {}: {}", m_source, why)
                                        : std::format("Cannot read {}: {} {}", m_source, m_path, why);
        logMessage(m_options.failures, message);
        return false;
    }

    [[nodiscard]] bool wrongType(const Json& json, std::string_view expected)
    {
        return fail("is {}, not {}", toString(json.type()), expected);
    }

    [[nodiscard]] bool readStruct(const Json& json, const TypeInfo& type, void* value)
    {
        if (!json.isObject())
        {
            return wrongType(json, "an object");
        }
        i64 version = 1;
        if (const Json* const written = json.find(kVersionKey))
        {
            version = written->toInteger().value_or(0);
            if (version < 1)
            {
                return fail("has a \"{}\" that is not a number from 1", kVersionKey);
            }
        }
        if (version > i64{type.version})
        {
            return fail(
                "comes from a newer version of the program: it is version {} of {}, and this one reads "
                "up to {}",
                version, type.name, type.version);
        }
        if (version == i64{type.version})
        {
            return readFields(json, type, value);
        }
        Json migrated = json;
        for (u32 from = static_cast<u32>(version); from < type.version; ++from)
        {
            const Migrations::Step* const step =
                m_options.migrations != nullptr ? m_options.migrations->find(type, from) : nullptr;
            if (step == nullptr)
            {
                return fail("is version {} of {}, and nothing brings it to version {}", version, type.name,
                            type.version);
            }
            if (!(*step)(migrated))
            {
                return fail("cannot be brought from version {} of {} to version {}", from, type.name,
                            from + 1);
            }
        }
        return readFields(migrated, type, value);
    }

    [[nodiscard]] bool readFields(const Json& json, const TypeInfo& type, void* value)
    {
        const usize outside = m_path.size();
        for (const JsonMember& member : json.members())
        {
            if (member.name == kTypeKey || member.name == kVersionKey)
            {
                continue;
            }
            m_path += m_path.empty() ? member.name : "." + member.name;
            const FieldInfo* const field = findField(type, member.name);
            if (field == nullptr)
            {
                logWarn("{}: {} is not a field of {}, ignored", m_source, m_path, type.name);
            }
            else if (!readValue(member.value, field->type(), field->meta, fieldAddress(*field, value)))
            {
                return false;
            }
            m_path.resize(outside);
        }
        return true;
    }

    [[nodiscard]] bool readComponents(const Json& json, u32 count, f32* components)
    {
        const std::span<const Json> elements = json.elements();
        if (!json.isArray() || elements.size() != count)
        {
            return fail("is not an array of {} numbers", count);
        }
        for (u32 i = 0; i < count; ++i)
        {
            const std::optional<f64> number = elements[i].toReal();
            if (!number)
            {
                return fail("is not an array of {} numbers", count);
            }
            components[i] = static_cast<f32>(*number);
        }
        return true;
    }

    [[nodiscard]] bool readList(const Json& json, const TypeInfo& type, const FieldMeta& meta, void* value)
    {
        if (!json.isArray())
        {
            return wrongType(json, "an array");
        }
        const usize outside = m_path.size();
        const std::span<const Json> elements = json.elements();
        type.list->resize(value, 0); // the elements start from their defaults
        type.list->resize(value, elements.size());
        for (usize i = 0; i < elements.size(); ++i)
        {
            m_path += std::format("[{}]", i);
            if (!readValue(elements[i], type.element(), meta, listElement(type, value, i)))
            {
                return false;
            }
            m_path.resize(outside);
        }
        return true;
    }

    // Everything but its range.
    [[nodiscard]] bool readPlain(const Json& json, const TypeInfo& type, void* value)
    {
        switch (type.kind)
        {
            case TypeKind::Bool:
                if (const std::optional<bool> boolean = json.toBool())
                {
                    *static_cast<bool*>(value) = *boolean;
                    return true;
                }
                return wrongType(json, "a bool");
            case TypeKind::Int:
            case TypeKind::UInt:
            {
                const std::optional<i64> integer = json.toInteger();
                if (!integer)
                {
                    return wrongType(json, "an integer");
                }
                return setIntegerValue(type, value, *integer) || fail("is {}: it does not fit", *integer);
            }
            case TypeKind::Real:
                if (const std::optional<f64> real = json.toReal())
                {
                    setRealValue(type, value, *real);
                    return true;
                }
                return wrongType(json, "a number");
            case TypeKind::Enum:
                if (json.string() == nullptr)
                {
                    return wrongType(json, "a string");
                }
                return setEnumName(type, value, *json.string()) ||
                       fail("is \"{}\": it must be one of {}", *json.string(), enumNames(type));
            case TypeKind::Vector:
            case TypeKind::Quaternion:
                return readComponents(json, componentCount(type), static_cast<f32*>(value));
            case TypeKind::String:
                if (json.string() == nullptr)
                {
                    return wrongType(json, "a string");
                }
                *static_cast<std::string*>(value) = *json.string();
                return true;
            case TypeKind::Guid:
            {
                if (json.string() == nullptr)
                {
                    return wrongType(json, "a string");
                }
                const std::optional<Guid> guid =
                    json.string()->empty() ? std::optional(Guid()) : guidFromText(*json.string());
                if (!guid)
                {
                    return fail("is \"{}\": it is not a GUID", *json.string());
                }
                *static_cast<Guid*>(value) = *guid;
                return true;
            }
            case TypeKind::Struct:
            case TypeKind::List:
            case TypeKind::Optional:
                break;
        }
        KAY_UNREACHABLE();
        return false;
    }

    [[nodiscard]] bool readValue(const Json& json, const TypeInfo& type, const FieldMeta& meta, void* value)
    {
        if (type.kind == TypeKind::Struct)
        {
            return readStruct(json, type, value);
        }
        if (type.kind == TypeKind::List)
        {
            return readList(json, type, meta, value);
        }
        if (type.kind == TypeKind::Optional)
        {
            type.list->resize(value, 0); // its value starts from the defaults
            if (json.isNull())
            {
                return true;
            }
            type.list->resize(value, 1);
            return readValue(json, type.element(), meta, listElement(type, value, 0));
        }
        if (!readPlain(json, type, value))
        {
            return false;
        }
        const std::string invalid = findInvalid(type, meta, value);
        if (invalid.starts_with('.')) // the component of a vector, then what is wrong with it
        {
            m_path += invalid.substr(0, 2);
        }
        return invalid.empty() || fail("{}", invalid.substr(invalid.find(' ') + 1));
    }

    [[nodiscard]] static std::string enumNames(const TypeInfo& type)
    {
        std::string names;
        for (const EnumValue& each : type.enumValues)
        {
            names += names.empty() ? "" : ", ";
            names += each.name;
        }
        return names;
    }

    std::string_view m_source;
    const JsonReadOptions& m_options;
    std::string m_path; // of the value it is reading: "nodes[3].name"
};

} // namespace

void Migrations::add(const TypeInfo& type, u32 version, Step step)
{
    KAY_ASSERT(version >= 1 && version < type.version);
    const bool added = m_steps.emplace(std::pair(type.id, version), std::move(step)).second;
    KAY_ASSERT_MSG(added, "Two steps from version {} of {}", version, type.name);
}

const Migrations::Step* Migrations::find(const TypeInfo& type, u32 version) const
{
    const auto step = m_steps.find({type.id, version});
    return step == m_steps.end() ? nullptr : &step->second;
}

Json toJson(const TypeInfo& type, const void* value)
{
    KAY_ASSERT(type.kind == TypeKind::Struct);
    Json object = Json::object();
    object.set(kTypeKey, Json(type.name));
    object.set(kVersionKey, Json(type.version));
    addFields(object, type, value);
    return object;
}

bool fromJson(const Json& json, const TypeInfo& type, void* value, std::string_view source,
              const JsonReadOptions& options)
{
    KAY_ASSERT(type.kind == TypeKind::Struct);
    return Reader(source, options).readRoot(json, type, value);
}

} // namespace kay::io
