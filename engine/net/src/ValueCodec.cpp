// SPDX-License-Identifier: MIT
#include "kay/net/ValueCodec.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>

#include "kay/core/Assert.h"
#include "kay/core/Hash.h"

namespace kay::net
{

namespace
{

// Of each of the three parts of a quaternion that travel.
constexpr u32 kRotationBits = 12;
constexpr f32 kLargestPart = 0.70710678f; // that the other three can have: 1 / sqrt(2)

constexpr u32 kMaxDepth = 16;          // of a value inside another
constexpr u64 kMaxElements = 1u << 16; // of a list
constexpr f64 kMaxSteps = 1ull << 52;  // whole numbers that an f64 still tells apart

f64 finite(f64 value)
{
    return std::isfinite(value) ? value : 0.0;
}

u64 zigzag(i64 value)
{
    return (static_cast<u64>(value) << 1) ^ static_cast<u64>(value >> 63);
}

i64 unzigzag(u64 value)
{
    return static_cast<i64>(value >> 1) ^ -static_cast<i64>(value & 1);
}

bool hasBothEnds(const FieldMeta& meta)
{
    return std::isfinite(meta.min) && std::isfinite(meta.max);
}

// The steps between the two ends of the range, the last one shorter than the others when it does not fit.
i64 stepCount(const FieldMeta& meta)
{
    const f64 steps = std::ceil((meta.max - meta.min) / meta.step);
    KAY_ASSERT_MSG(steps >= 1.0 && steps <= kMaxSteps, "A range of {} steps", steps);
    return static_cast<i64>(steps);
}

void writeReal(BitWriter& writer, f64 value, const FieldMeta& meta, bool isSingle)
{
    value = std::clamp(finite(value), meta.min, meta.max);
    if (meta.step <= 0.0)
    {
        if (isSingle)
        {
            writer.real(static_cast<f32>(value));
        }
        else
        {
            writer.bits(std::bit_cast<u64>(value), 64);
        }
    }
    else if (hasBothEnds(meta))
    {
        const i64 count = stepCount(meta);
        writer.ranged(std::clamp<i64>(std::llround((value - meta.min) / meta.step), 0, count), 0, count);
    }
    else
    {
        const f64 steps = std::clamp(value / meta.step, -kMaxSteps, kMaxSteps);
        writer.number(zigzag(std::llround(steps)));
    }
}

f64 readReal(BitReader& reader, const FieldMeta& meta, bool isSingle)
{
    f64 value = 0.0;
    if (meta.step <= 0.0)
    {
        value = isSingle ? static_cast<f64>(reader.real()) : std::bit_cast<f64>(reader.bits(64));
    }
    else if (hasBothEnds(meta))
    {
        value =
            std::min(meta.min + static_cast<f64>(reader.ranged(0, stepCount(meta))) * meta.step, meta.max);
    }
    else
    {
        value = static_cast<f64>(unzigzag(reader.number())) * meta.step;
    }
    const f64 largest =
        isSingle ? static_cast<f64>(std::numeric_limits<f32>::max()) : std::numeric_limits<f64>::max();
    // The ends of the range as an f32 holds them are a little further than they are written.
    const f64 margin =
        isSingle ? 1e-6 * std::max({1.0, std::abs(finite(meta.min)), std::abs(finite(meta.max))}) : 0.0;
    if (!std::isfinite(value) || std::abs(value) > largest || value < meta.min - margin ||
        value > meta.max + margin)
    {
        reader.fail();
        return std::clamp(0.0, meta.min, meta.max);
    }
    return value;
}

std::array<f32, 4> loadRotation(const void* value)
{
    std::array<f32, 4> parts;
    std::memcpy(parts.data(), value, sizeof(parts));
    return parts;
}

// The largest of the four parts can be found from the others, and its sign turned into a plus: q and -q are
// the same rotation.
void writeRotation(BitWriter& writer, const void* value)
{
    std::array<f32, 4> parts = loadRotation(value);
    f32 squares = 0.0f;
    for (const f32 part : parts)
    {
        squares += part * part;
    }
    if (!std::isfinite(squares) || squares < 1e-12f)
    {
        parts = {0.0f, 0.0f, 0.0f, 1.0f};
        squares = 1.0f;
    }
    u32 largest = 0;
    for (u32 i = 1; i < parts.size(); ++i)
    {
        largest = std::abs(parts[i]) > std::abs(parts[largest]) ? i : largest;
    }
    const f32 scale = (parts[largest] < 0.0f ? -1.0f : 1.0f) / std::sqrt(squares);
    writer.bits(largest, 2);
    for (u32 i = 0; i < parts.size(); ++i)
    {
        if (i != largest)
        {
            writer.quantized(parts[i] * scale, -kLargestPart, kLargestPart, kRotationBits);
        }
    }
}

void readRotation(BitReader& reader, void* value)
{
    std::array<f32, 4> parts{};
    const u64 largest = reader.bits(2);
    f32 squares = 0.0f;
    for (u32 i = 0; i < parts.size(); ++i)
    {
        if (i != largest)
        {
            parts[i] = reader.quantized(-kLargestPart, kLargestPart, kRotationBits);
            squares += parts[i] * parts[i];
        }
    }
    // Three parts that are too large together are of no rotation: normalized, they become the nearest.
    parts[largest] = std::sqrt(std::max(1.0f - squares, 0.0f));
    const f32 length = std::sqrt(squares + parts[largest] * parts[largest]);
    for (f32& part : parts)
    {
        part /= length;
    }
    std::memcpy(value, parts.data(), sizeof(parts));
}

void writeInteger(BitWriter& writer, const TypeInfo& type, const void* value, const FieldMeta& meta)
{
    const i64 integer = integerValue(type, value);
    if (!meta.choices.empty())
    {
        const auto found = std::ranges::find(meta.choices, static_cast<u32>(integer));
        const i64 last = static_cast<i64>(meta.choices.size()) - 1;
        writer.ranged(std::min<i64>(found - meta.choices.begin(), last), 0, last);
    }
    else if (hasBothEnds(meta) && std::abs(meta.min) < kMaxSteps && std::abs(meta.max) < kMaxSteps)
    {
        const auto min = static_cast<i64>(std::ceil(meta.min));
        const auto max = static_cast<i64>(std::floor(meta.max));
        writer.ranged(std::clamp(integer, min, max), min, max);
    }
    else if (type.kind == TypeKind::UInt)
    {
        writer.number(static_cast<u64>(integer));
    }
    else
    {
        writer.number(zigzag(integer));
    }
}

void readInteger(BitReader& reader, const TypeInfo& type, void* value, const FieldMeta& meta)
{
    i64 integer = 0;
    if (!meta.choices.empty())
    {
        integer =
            meta.choices[static_cast<usize>(reader.ranged(0, static_cast<i64>(meta.choices.size()) - 1))];
    }
    else if (hasBothEnds(meta) && std::abs(meta.min) < kMaxSteps && std::abs(meta.max) < kMaxSteps)
    {
        integer =
            reader.ranged(static_cast<i64>(std::ceil(meta.min)), static_cast<i64>(std::floor(meta.max)));
    }
    else
    {
        const u64 number = reader.number();
        integer = type.kind == TypeKind::UInt ? static_cast<i64>(number) : unzigzag(number);
    }
    if (!setIntegerValue(type, value, integer) || !findInvalid(type, meta, value).empty())
    {
        reader.fail();
    }
}

void write(BitWriter& writer, const TypeInfo& type, const void* value, const FieldMeta& meta, u32 depth)
{
    KAY_ASSERT_MSG(depth <= kMaxDepth, "A {} holds itself too many times", type.name);
    switch (type.kind)
    {
        case TypeKind::Bool:
            writer.boolean(*static_cast<const bool*>(value));
            break;
        case TypeKind::Int:
        case TypeKind::UInt:
            writeInteger(writer, type, value, meta);
            break;
        case TypeKind::Real:
            writeReal(writer, realValue(type, value), meta, type.size == sizeof(f32));
            break;
        case TypeKind::Enum:
        {
            const i64 integer = integerValue(type, value);
            const auto found = std::ranges::find(type.enumValues, integer, &EnumValue::value);
            const i64 last = static_cast<i64>(type.enumValues.size()) - 1;
            writer.ranged(found != type.enumValues.end() ? found - type.enumValues.begin() : 0, 0, last);
            break;
        }
        case TypeKind::Vector:
            for (u32 i = 0; i < type.componentCount; ++i)
            {
                f32 part = 0.0f;
                std::memcpy(&part, static_cast<const std::byte*>(value) + i * sizeof(f32), sizeof(f32));
                writeReal(writer, static_cast<f64>(part), meta, true);
            }
            break;
        case TypeKind::Quaternion:
            writeRotation(writer, value);
            break;
        case TypeKind::String:
            writer.blob(std::as_bytes(std::span(*static_cast<const std::string*>(value))));
            break;
        case TypeKind::Guid:
        {
            const Guid& guid = *static_cast<const Guid*>(value);
            writer.bits(guid.high, 64);
            writer.bits(guid.low, 64);
            break;
        }
        case TypeKind::Struct:
            for (const FieldInfo& field : type.fields)
            {
                if (!hasFlag(field.meta.flags, FieldFlags::Local))
                {
                    write(writer, field.type(), fieldAddress(field, value), field.meta, depth + 1);
                }
            }
            break;
        case TypeKind::List:
        case TypeKind::Optional:
        {
            const usize count = listSize(type, value);
            if (type.kind == TypeKind::Optional)
            {
                writer.boolean(count != 0);
            }
            else
            {
                KAY_ASSERT_MSG(count <= kMaxElements, "A list of {} elements does not travel", count);
                writer.number(count);
            }
            for (usize i = 0; i < count; ++i)
            {
                write(writer, type.element(), listElement(type, value, i), meta, depth + 1);
            }
            break;
        }
    }
}

void read(BitReader& reader, const TypeInfo& type, void* value, const FieldMeta& meta, u32 depth)
{
    KAY_ASSERT_MSG(depth <= kMaxDepth, "A {} holds itself too many times", type.name);
    switch (type.kind)
    {
        case TypeKind::Bool:
            *static_cast<bool*>(value) = reader.boolean();
            break;
        case TypeKind::Int:
        case TypeKind::UInt:
            readInteger(reader, type, value, meta);
            break;
        case TypeKind::Real:
            setRealValue(type, value, readReal(reader, meta, type.size == sizeof(f32)));
            break;
        case TypeKind::Enum:
        {
            const i64 last = static_cast<i64>(type.enumValues.size()) - 1;
            const EnumValue& chosen = type.enumValues[static_cast<usize>(reader.ranged(0, last))];
            static_cast<void>(setIntegerValue(type, value, chosen.value));
            break;
        }
        case TypeKind::Vector:
            for (u32 i = 0; i < type.componentCount; ++i)
            {
                const auto part = static_cast<f32>(readReal(reader, meta, true));
                std::memcpy(static_cast<std::byte*>(value) + i * sizeof(f32), &part, sizeof(f32));
            }
            break;
        case TypeKind::Quaternion:
            readRotation(reader, value);
            break;
        case TypeKind::String:
        {
            const std::span<const std::byte> text = reader.blob();
            static_cast<std::string*>(value)->assign(reinterpret_cast<const char*>(text.data()), text.size());
            break;
        }
        case TypeKind::Guid:
        {
            Guid& guid = *static_cast<Guid*>(value);
            guid.high = reader.bits(64);
            guid.low = reader.bits(64);
            break;
        }
        case TypeKind::Struct:
            for (const FieldInfo& field : type.fields)
            {
                if (!hasFlag(field.meta.flags, FieldFlags::Local))
                {
                    read(reader, field.type(), fieldAddress(field, value), field.meta, depth + 1);
                }
            }
            break;
        case TypeKind::List:
        case TypeKind::Optional:
        {
            u64 count = type.kind == TypeKind::Optional ? (reader.boolean() ? 1u : 0u) : reader.number();
            // Nobody makes this program reserve more than the message can hold.
            if (reader.hasFailed() || count > kMaxElements || count > reader.remainingBits())
            {
                reader.fail();
                count = 0;
            }
            type.list->resize(value, static_cast<usize>(count));
            for (usize i = 0; i < count && !reader.hasFailed(); ++i)
            {
                read(reader, type.element(), listElement(type, value, i), meta, depth + 1);
            }
            break;
        }
    }
}

// Every number, one after the other: the names are of no matter to the bits, but fields that have changed
// name have changed meaning.
class Description
{
public:
    void add(const TypeInfo& type, const FieldMeta& meta, u32 depth)
    {
        KAY_ASSERT_MSG(depth <= kMaxDepth, "A {} holds itself too many times", type.name);
        addText(type.name);
        addNumber(static_cast<u64>(type.kind));
        addNumber(type.size);
        addNumber(type.componentCount);
        addNumber(std::bit_cast<u64>(meta.min));
        addNumber(std::bit_cast<u64>(meta.max));
        addNumber(std::bit_cast<u64>(meta.step));
        for (const u32 choice : meta.choices)
        {
            addNumber(choice);
        }
        for (const EnumValue& value : type.enumValues)
        {
            addText(value.name);
            addNumber(static_cast<u64>(value.value));
        }
        for (const FieldInfo& field : type.fields)
        {
            if (!hasFlag(field.meta.flags, FieldFlags::Local))
            {
                addText(field.name);
                add(field.type(), field.meta, depth + 1);
            }
        }
        if (hasElements(type.kind))
        {
            add(type.element(), meta, depth + 1);
        }
    }
    [[nodiscard]] u64 hash() const { return hash64(std::as_bytes(std::span(m_numbers))); }

private:
    void addNumber(u64 number) { m_numbers.push_back(number); }
    void addText(std::string_view text) { m_numbers.push_back(typeId(text)); }

    std::vector<u64> m_numbers;
};

} // namespace

void writeValue(BitWriter& writer, const TypeInfo& type, const void* value, const FieldMeta& meta)
{
    write(writer, type, value, meta, 0);
}

void readValue(BitReader& reader, const TypeInfo& type, void* value, const FieldMeta& meta)
{
    read(reader, type, value, meta, 0);
}

u64 wireHash(const TypeInfo& type)
{
    Description description;
    description.add(type, {}, 0);
    return description.hash();
}

} // namespace kay::net
