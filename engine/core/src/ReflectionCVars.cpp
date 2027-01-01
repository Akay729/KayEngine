// SPDX-License-Identifier: MIT
#include "kay/core/ReflectionCVars.h"

#include <format>
#include <string>
#include <utility>
#include <vector>

#include "kay/core/Assert.h"

namespace kay
{
namespace
{

[[nodiscard]] CVarFlags variableFlags(FieldFlags flags)
{
    return (hasFlag(flags, FieldFlags::Saved) ? CVarFlags::Saved : CVarFlags::None) |
           (hasFlag(flags, FieldFlags::Development) ? CVarFlags::Development : CVarFlags::None);
}

// A number that can only be one of `choices`: an enum whose names are the numbers. A value in between, which
// the program can set, counts as the nearest.
void addChoice(CVarRegistry& registry, const CVarDesc& desc, u32& value, std::span<const u32> choices)
{
    std::vector<std::string> names;
    for (const u32 choice : choices)
    {
        names.push_back(std::to_string(choice));
    }
    const auto nearest = [&value, choices]
    {
        const auto distance = [&value](u32 choice)
        {
            return choice > value ? choice - value : value - choice;
        };
        usize best = 0;
        for (usize i = 1; i < choices.size(); ++i)
        {
            if (distance(choices[i]) < distance(choices[best]))
            {
                best = i;
            }
        }
        return best;
    };
    registry.addEnum(desc, std::move(names), nearest,
                     [&value, choices](usize index) { value = choices[index]; });
}

void addEnum(CVarRegistry& registry, const CVarDesc& desc, const TypeInfo& type, void* value)
{
    std::vector<std::string> names;
    for (const EnumValue& each : type.enumValues)
    {
        names.emplace_back(each.name);
    }
    registry.addEnum(
        desc, std::move(names),
        [&type, value]
        {
            const i64 held = integerValue(type, value);
            usize index = 0;
            while (index < type.enumValues.size() && type.enumValues[index].value != held)
            {
                ++index;
            }
            return index;
        },
        [&type, value](usize index)
        {
            const bool set = setIntegerValue(type, value, type.enumValues[index].value);
            KAY_ASSERT(set);
        });
}

} // namespace

void addVariables(CVarRegistry& registry, std::string_view prefix, const TypeInfo& type, void* object)
{
    KAY_ASSERT(type.kind == TypeKind::Struct);
    for (const FieldInfo& field : type.fields)
    {
        const FieldMeta& meta = field.meta;
        const TypeInfo& fieldType = field.type();
        void* const value = fieldAddress(field, object);
        const std::string name =
            meta.variable.empty() ? std::format("{}.{}", prefix, field.name) : std::string(meta.variable);
        if (fieldType.kind == TypeKind::Struct)
        {
            addVariables(registry, name, fieldType, value);
            continue;
        }
        const CVarDesc desc = {name, meta.description, variableFlags(meta.flags)};
        if (fieldType.kind == TypeKind::Bool)
        {
            registry.addBool(desc, *static_cast<bool*>(value));
        }
        else if (fieldType.kind == TypeKind::String)
        {
            registry.addString(desc, *static_cast<std::string*>(value));
        }
        else if (fieldType.kind == TypeKind::Enum)
        {
            addEnum(registry, desc, fieldType, value);
        }
        else if (isSameType(fieldType, typeOf<u32>()) && !meta.choices.empty())
        {
            addChoice(registry, desc, *static_cast<u32*>(value), meta.choices);
        }
        else if (isSameType(fieldType, typeOf<u32>()) && std::in_range<u32>(static_cast<i64>(meta.max)))
        {
            registry.addInt(desc, *static_cast<u32*>(value), static_cast<u32>(meta.min),
                            static_cast<u32>(meta.max));
        }
        else if (isSameType(fieldType, typeOf<f32>()) && meta.hasRange())
        {
            registry.addReal(desc, *static_cast<f32*>(value), static_cast<f32>(meta.min),
                             static_cast<f32>(meta.max));
        }
        else
        {
            KAY_ASSERT_MSG(false, "{} cannot be a variable: its type, or its range", name);
        }
    }
}

} // namespace kay
