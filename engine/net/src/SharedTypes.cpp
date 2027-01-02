// SPDX-License-Identifier: MIT
#include "kay/net/SharedTypes.h"

#include <span>

#include "kay/core/Hash.h"
#include "kay/net/ValueCodec.h"

namespace kay::net
{

KAY_REFLECT(SharedId, "net.SharedId", 1, KAY_FIELD(number))

SharedType::SharedType(const TypeInfo& info) : m_info(&info)
{
    KAY_ASSERT_MSG(info.kind == TypeKind::Struct, "What is shared is a struct with its fields");
    for (const FieldInfo& field : info.fields)
    {
        if (!hasFlag(field.meta.flags, FieldFlags::Local))
        {
            m_fields.push_back(&field);
        }
    }
    KAY_ASSERT_MSG(m_fields.size() <= kMaxFields, "{} has too many fields to be shared", info.name);
}

u64 SharedTypes::hash() const
{
    std::vector<u64> hashes;
    for (const std::unique_ptr<SharedType>& type : m_types)
    {
        hashes.push_back(wireHash(type->info()));
    }
    return hash64(std::as_bytes(std::span(hashes)));
}

} // namespace kay::net
