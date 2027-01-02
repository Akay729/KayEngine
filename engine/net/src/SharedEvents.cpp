// SPDX-License-Identifier: MIT
#include "kay/net/SharedEvents.h"

#include <algorithm>
#include <bit>
#include <span>

#include "kay/core/Hash.h"
#include "kay/core/Log.h"

namespace kay::net
{

namespace
{

constexpr Channel kEventsChannel{kFirstEngineChannel + 1};
constexpr u32 kPlayerBits = 16;

} // namespace

void SharedEvents::add(std::unique_ptr<Message> message)
{
    const bool isNew = std::ranges::none_of(m_messages, [&](const std::unique_ptr<Message>& other)
                                            { return other->info == message->info; });
    KAY_ASSERT_MSG(isNew, "{} has been added already", message->info->name);
    KAY_ASSERT_MSG(m_session == nullptr, "{} is added after the session has begun", message->info->name);
    m_messages.push_back(std::move(message));
}

u64 SharedEvents::hash() const
{
    std::vector<u64> hashes;
    for (const std::unique_ptr<Message>& message : m_messages)
    {
        hashes.push_back(static_cast<u64>(message->kind));
        hashes.push_back(wireHash(*message->info));
    }
    return hash64(std::as_bytes(std::span(hashes)));
}

u32 SharedEvents::indexBits() const
{
    return static_cast<u32>(std::bit_width(m_messages.size()));
}

bool SharedEvents::send(Kind kind, const TypeInfo& type, PlayerId player, PeerId peer, const void* value)
{
    const auto found = std::ranges::find_if(m_messages, [&type](const std::unique_ptr<Message>& message)
                                            { return message->info == &type; });
    KAY_ASSERT_MSG(found != m_messages.end() && (*found)->kind == kind,
                   "{} has not been added as it is sent, a command or an event", type.name);
    KAY_ASSERT_MSG(kind == Kind::Command || isHost(), "{}: only the host sends events", type.name);
    Message& message = **found;
    const bool isForHere =
        isHost() && (kind == Kind::Command || peer == PeerId::None || peer == PeerId::Host);
    if (m_session != nullptr && !(kind == Kind::Command && isForHere))
    {
        BitWriter writer(m_bytes);
        writer.bits(static_cast<u64>(found - m_messages.begin()), indexBits());
        if (kind == Kind::Command)
        {
            writer.bits(static_cast<u64>(player), kPlayerBits);
        }
        writeValue(writer, type, value);
        const std::span<const std::byte> bytes = writer.finish();
        if (kind == Kind::Command)
        {
            return m_session->send(PeerId::Host, kEventsChannel, message.delivery, Lane::Urgent, bytes);
        }
        if (peer == PeerId::None)
        {
            m_session->sendToAll(kEventsChannel, message.delivery, Lane::Urgent, bytes);
        }
        else if (peer != PeerId::Host)
        {
            return m_session->send(peer, kEventsChannel, message.delivery, Lane::Urgent, bytes);
        }
    }
    // Last, for it can send others, which everybody must hear after this one.
    if (isForHere)
    {
        message.handle(player, value);
    }
    return true;
}

bool SharedEvents::take(const SessionEvent& event)
{
    if (event.kind != SessionEvent::Kind::Message || event.channel != kEventsChannel)
    {
        return false;
    }
    if (!read(event))
    {
        if (isHost())
        {
            logWarn("A guest has sent a command that is not understood: it is put out");
            m_session->remove(event.peer, "its messages are not understood");
        }
        else
        {
            logWarn("The host has sent an event that is not understood");
        }
    }
    return true;
}

bool SharedEvents::read(const SessionEvent& event)
{
    BitReader reader(event.bytes);
    const u64 index = reader.bits(indexBits());
    if (reader.hasFailed() || index >= m_messages.size())
    {
        return false;
    }
    Message& message = *m_messages[index];
    if ((message.kind == Kind::Command) != isHost())
    {
        return false;
    }
    if (message.kind == Kind::Event)
    {
        return message.read(reader, PlayerId::None);
    }
    const PlayerId id{static_cast<u16>(reader.bits(kPlayerBits))};
    const Player* const player = m_session->player(id);
    return player != nullptr && player->peer == event.peer && message.read(reader, id);
}

} // namespace kay::net
