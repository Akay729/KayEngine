// SPDX-License-Identifier: MIT
// The binary half of kay/io/Serialize.h.
//
// A block is a header, the record of the root, and what the records point to: texts, and arrays of records,
// each right after what the one before pointed to, in the order of the fields. There is a single way to write
// a value, so a block where something is elsewhere is wrong, and a check goes through it once.
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <format>
#include <limits>
#include <string>

#include "kay/core/Guid.h"
#include "kay/core/Hash.h"
#include "kay/io/Serialize.h"

namespace kay::io
{
namespace
{

static_assert(std::endian::native == std::endian::little, "binary blocks are little-endian");

constexpr std::array<char, 4> kMagic = {'K', 'A', 'Y', 'B'};
// Of the layout described here: it changes with it, for every type.
constexpr u32 kFormatVersion = 1;
// Where an array of records starts, so that a GPU or SIMD instructions can read it where it is.
constexpr usize kListAlignment = 16;
// How deep the lists inside lists go, as in a JSON text.
constexpr u32 kMaxDepth = Json::kMaxDepth;

struct Header
{
    std::array<char, 4> magic = kMagic;
    u32 formatVersion = kFormatVersion;
    u64 typeId = 0;
    u64 description = 0; // descriptionHash
    u64 size = 0;        // of the block, header included
};
static_assert(sizeof(Header) == 32 && std::is_trivially_copyable_v<Header>);

// In the place of a text, of a list or of an optional. An empty one has no offset.
struct Reference
{
    u32 offset = 0; // from the start of the block
    u32 count = 0;  // of characters, or of elements
};
static_assert(sizeof(Reference) == 8);

struct Layout
{
    usize size = 0;
    usize alignment = 1;
};

[[nodiscard]] constexpr usize alignUp(usize value, usize alignment)
{
    return (value + alignment - 1) / alignment * alignment;
}

[[nodiscard]] bool isPlain(TypeKind kind)
{
    return kind != TypeKind::String && !hasElements(kind) && kind != TypeKind::Struct;
}

// The record of a value: the bytes it has in memory for what is plain, a Reference for a text, a list and an
// optional, and for a struct the records of its fields, each at a multiple of its alignment, as a C++
// compiler does.
[[nodiscard]] Layout layoutOf(const TypeInfo& type)
{
    switch (type.kind)
    {
        case TypeKind::String:
        case TypeKind::List:
        case TypeKind::Optional:
            return {sizeof(Reference), alignof(Reference)};
        case TypeKind::Struct:
        {
            Layout layout;
            for (const FieldInfo& field : type.fields)
            {
                const Layout inside = layoutOf(field.type());
                layout.size = alignUp(layout.size, inside.alignment) + inside.size;
                layout.alignment = std::max(layout.alignment, inside.alignment);
            }
            layout.size = std::max<usize>(alignUp(layout.size, layout.alignment), 1);
            return layout;
        }
        default:
            return {type.size, type.alignment};
    }
}

// Calls `use(field, offset in the record)` for each field, until it returns false. False if it did.
template <typename Use>
bool forEachField(const TypeInfo& type, const Use& use)
{
    usize offset = 0;
    for (const FieldInfo& field : type.fields)
    {
        const Layout layout = layoutOf(field.type());
        offset = alignUp(offset, layout.alignment);
        if (!use(field, offset))
        {
            return false;
        }
        offset += layout.size;
    }
    return true;
}

// The record of `type` has the same bytes as the type in memory.
[[nodiscard]] bool isLikeMemory(const TypeInfo& type)
{
    if (isPlain(type.kind))
    {
        return true;
    }
    return type.kind == TypeKind::Struct && layoutOf(type).size == type.size &&
           forEachField(type, [](const FieldInfo& field, usize offset)
                        { return offset == field.offset && isLikeMemory(field.type()); });
}

template <typename T>
[[nodiscard]] T readAt(std::span<const std::byte> block, usize offset)
{
    T value;
    std::memcpy(&value, block.data() + offset, sizeof(T));
    return value;
}

class Writer
{
public:
    [[nodiscard]] std::vector<std::byte> write(const TypeInfo& type, const void* value)
    {
        m_block.resize(alignUp(sizeof(Header), kListAlignment));
        const usize root = append(layoutOf(type).size, kListAlignment);
        writeRecord(type, value, root, 0);
        const Header header = {
            .typeId = type.id, .description = descriptionHash(type), .size = m_block.size()};
        std::memcpy(m_block.data(), &header, sizeof(header));
        return std::move(m_block);
    }

private:
    // Zeros at the end of the block. The place where they start.
    [[nodiscard]] usize append(usize size, usize alignment)
    {
        const usize offset = alignUp(m_block.size(), alignment);
        m_block.resize(offset + size);
        KAY_ASSERT_MSG(m_block.size() <= std::numeric_limits<u32>::max(), "A binary block is beyond 4 GiB");
        return offset;
    }

    void writeReference(usize at, usize offset, usize count)
    {
        const Reference reference = {static_cast<u32>(offset), static_cast<u32>(count)};
        std::memcpy(m_block.data() + at, &reference, sizeof(reference));
    }

    void writeRecord(const TypeInfo& type, const void* value, usize at, u32 depth)
    {
        KAY_ASSERT_MSG(depth <= kMaxDepth, "A {} holds itself too many times", type.name);
        if (isPlain(type.kind))
        {
            std::memcpy(m_block.data() + at, value, type.size);
        }
        else if (type.kind == TypeKind::String)
        {
            const std::string& text = *static_cast<const std::string*>(value);
            if (!text.empty())
            {
                const usize offset = append(text.size(), 1);
                std::memcpy(m_block.data() + offset, text.data(), text.size());
                writeReference(at, offset, text.size());
            }
        }
        else if (type.kind == TypeKind::Struct)
        {
            forEachField(type,
                         [&](const FieldInfo& field, usize offset)
                         {
                             writeRecord(field.type(), fieldAddress(field, value), at + offset, depth + 1);
                             return true;
                         });
        }
        else if (const usize count = listSize(type, value); count > 0)
        {
            const usize stride = layoutOf(type.element()).size;
            const usize offset = append(count * stride, kListAlignment);
            writeReference(at, offset, count);
            for (usize i = 0; i < count; ++i)
            {
                writeRecord(type.element(), listElement(type, value, i), offset + i * stride, depth + 1);
            }
        }
    }

    std::vector<std::byte> m_block;
};

// Goes through a block as Writer wrote it.
class Checker
{
public:
    explicit Checker(std::span<const std::byte> block) : m_block(block) {}

    // What is wrong with it; empty when nothing is.
    [[nodiscard]] std::string check(const TypeInfo& type, usize root)
    {
        const usize size = layoutOf(type).size;
        if (root > m_block.size() || size > m_block.size() - root)
        {
            return "it is cut short";
        }
        m_end = root + size;
        if (std::string wrong = checkRecord(type, {}, root, 0); !wrong.empty())
        {
            return wrong;
        }
        return m_end == m_block.size() ? std::string() : "there is something after its end";
    }

private:
    // Takes `count` records of `stride` bytes where the next ones must be. nullopt when they are elsewhere,
    // or beyond the end.
    [[nodiscard]] bool take(const Reference& reference, usize stride, usize alignment)
    {
        const usize expected = alignUp(m_end, alignment);
        if (reference.offset != expected || expected > m_block.size() ||
            reference.count > (m_block.size() - expected) / stride)
        {
            return false;
        }
        m_end = expected + reference.count * stride;
        return true;
    }

    [[nodiscard]] std::string checkRecord(const TypeInfo& type, const FieldMeta& meta, usize at, u32 depth)
    {
        if (depth > kMaxDepth)
        {
            return "it is too deep";
        }
        const std::byte* const record = m_block.data() + at;
        if (type.kind == TypeKind::Bool)
        {
            return *record <= std::byte{1} ? std::string() : " is not a bool";
        }
        if (type.kind == TypeKind::UInt && type.size == sizeof(u64) &&
            !std::in_range<i64>(readAt<u64>(m_block, at)))
        {
            return " is too large";
        }
        if (isPlain(type.kind))
        {
            return findInvalid(type, meta, record);
        }
        if (type.kind == TypeKind::Struct)
        {
            std::string wrong;
            forEachField(type,
                         [&](const FieldInfo& field, usize offset)
                         {
                             wrong = checkRecord(field.type(), field.meta, at + offset, depth + 1);
                             if (!wrong.empty())
                             {
                                 wrong = std::format(".{}{}", field.name, wrong);
                             }
                             return wrong.empty();
                         });
            return wrong;
        }
        const Reference reference = readAt<Reference>(m_block, at);
        if (reference.count == 0)
        {
            return reference.offset == 0 ? std::string() : " is empty, and somewhere";
        }
        if (type.kind == TypeKind::String)
        {
            return take(reference, 1, 1) ? std::string() : " is not where it must be";
        }
        if (type.kind == TypeKind::Optional && reference.count > 1)
        {
            return " has more than one value";
        }
        const TypeInfo& element = type.element();
        const usize stride = layoutOf(element).size;
        if (!take(reference, stride, kListAlignment))
        {
            return " is not where it must be";
        }
        for (usize i = 0; i < reference.count; ++i)
        {
            if (const std::string wrong =
                    checkRecord(element, meta, reference.offset + i * stride, depth + 1);
                !wrong.empty())
            {
                return type.kind == TypeKind::Optional ? wrong : std::format("[{}]{}", i, wrong);
            }
        }
        return {};
    }

    std::span<const std::byte> m_block;
    usize m_end = 0; // of what has been checked so far
};

void addDescription(Hasher& hasher, const TypeInfo& type, std::vector<const TypeInfo*>& seen)
{
    hasher.add(static_cast<u32>(type.kind));
    hasher.add(u64{type.size});
    hasher.add(type.componentCount);
    if (hasElements(type.kind))
    {
        addDescription(hasher, type.element(), seen);
        return;
    }
    hasher.add(type.name);
    // A struct can hold a list of itself: the name is enough the second time.
    if (std::ranges::find(seen, &type) != seen.end())
    {
        return;
    }
    seen.push_back(&type);
    hasher.add(type.version);
    hasher.add(static_cast<u64>(type.enumValues.size()));
    for (const EnumValue& each : type.enumValues)
    {
        hasher.add(each.name);
        hasher.add(static_cast<u64>(each.value));
    }
    hasher.add(static_cast<u64>(type.fields.size()));
    for (const FieldInfo& field : type.fields)
    {
        hasher.add(field.name);
        addDescription(hasher, field.type(), seen);
    }
}

} // namespace

u64 descriptionHash(const TypeInfo& type)
{
    Hasher hasher;
    hasher.add(kFormatVersion);
    std::vector<const TypeInfo*> seen;
    addDescription(hasher, type, seen);
    return hasher.finish().low;
}

std::vector<std::byte> toBinary(const TypeInfo& type, const void* value)
{
    KAY_ASSERT(type.kind == TypeKind::Struct);
    return Writer().write(type, value);
}

std::optional<BinaryValue> BinaryValue::open(std::span<const std::byte> block, const TypeInfo& type,
                                             std::string_view name)
{
    KAY_ASSERT(type.kind == TypeKind::Struct);
    const auto refuse = [name](std::string_view why) -> std::optional<BinaryValue>
    {
        logError("Cannot read {}: {}", name, why);
        return std::nullopt;
    };
    if (block.size() < sizeof(Header))
    {
        return refuse("it is cut short");
    }
    if (std::bit_cast<std::uintptr_t>(block.data()) % kBinaryAlignment != 0)
    {
        KAY_ASSERT_MSG(false, "{} does not start at a multiple of {} bytes", name, kBinaryAlignment);
        return refuse("it is not aligned in memory");
    }
    const Header header = readAt<Header>(block, 0);
    if (header.magic != kMagic || header.formatVersion != kFormatVersion || header.typeId != type.id)
    {
        return refuse(std::format("it is not a {} as this program writes them", type.name));
    }
    if (header.description != descriptionHash(type))
    {
        return refuse(std::format("it was written with another description of {}", type.name));
    }
    if (header.size != block.size())
    {
        return refuse(std::format("it has {} bytes instead of {}", block.size(), header.size));
    }
    const usize root = alignUp(sizeof(Header), kListAlignment);
    std::string wrong = Checker(block).check(type, root);
    if (!wrong.empty())
    {
        return refuse(wrong.starts_with('.') ? wrong.substr(1) : wrong);
    }
    return BinaryValue(block, type, root);
}

BinaryValue BinaryValue::field(std::string_view name) const
{
    KAY_ASSERT(m_type->kind == TypeKind::Struct);
    const FieldInfo* found = nullptr;
    usize place = 0;
    forEachField(*m_type,
                 [&](const FieldInfo& field, usize offset)
                 {
                     found = field.name == name ? &field : nullptr;
                     place = offset;
                     return found == nullptr;
                 });
    if (found == nullptr)
    {
        panic("{} has no field '{}'", m_type->name, name);
    }
    return {m_block, found->type(), m_offset + place};
}

usize BinaryValue::size() const
{
    KAY_ASSERT(hasElements(m_type->kind));
    return readAt<Reference>(m_block, m_offset).count;
}

BinaryValue BinaryValue::element(usize index) const
{
    KAY_ASSERT(index < size());
    const TypeInfo& element = m_type->element();
    return {m_block, element, readAt<Reference>(m_block, m_offset).offset + index * layoutOf(element).size};
}

std::string_view BinaryValue::text() const
{
    KAY_ASSERT(m_type->kind == TypeKind::String);
    const Reference reference = readAt<Reference>(m_block, m_offset);
    return {reinterpret_cast<const char*>(m_block.data() + reference.offset), reference.count};
}

const void* BinaryValue::plainElements(const TypeInfo& element) const
{
    KAY_ASSERT(m_type->kind == TypeKind::List && isSameType(m_type->element(), element));
    return isLikeMemory(element) ? m_block.data() + readAt<Reference>(m_block, m_offset).offset : nullptr;
}

void BinaryValue::copyTo(void* value) const
{
    if (isPlain(m_type->kind))
    {
        std::memcpy(value, m_block.data() + m_offset, m_type->size);
    }
    else if (m_type->kind == TypeKind::String)
    {
        *static_cast<std::string*>(value) = text();
    }
    else if (m_type->kind == TypeKind::Struct)
    {
        forEachField(
            *m_type,
            [&](const FieldInfo& field, usize offset)
            {
                BinaryValue(m_block, field.type(), m_offset + offset).copyTo(fieldAddress(field, value));
                return true;
            });
    }
    else
    {
        const usize count = size();
        m_type->list->resize(value, count);
        for (usize i = 0; i < count; ++i)
        {
            element(i).copyTo(listElement(*m_type, value, i));
        }
    }
}

} // namespace kay::io
