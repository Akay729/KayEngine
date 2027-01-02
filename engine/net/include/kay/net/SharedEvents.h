// SPDX-License-Identifier: MIT
#pragma once

#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include "kay/core/Assert.h"
#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/net/BitStream.h"
#include "kay/net/Session.h"
#include "kay/net/ValueCodec.h"

namespace kay::net
{

// What happens once, while a component tells how things are. A command goes from a player to the host, which
// decides what comes of it; an event goes from the host to everybody. Both are values of a described type
// (KAY_REFLECT), and the game never writes a byte. The host and its guests add the same ones, in the same
// order.
//
//     SharedEvents events;
//     events.addCommand<OpenDoor>([&](PlayerId player, const OpenDoor& command) { ... }); // on the host only
//     events.addEvent<DoorCreaked>([&](const DoorCreaked& event) { ... });                // on every
//     computer events.setSession(&session);
//     // at each frame:
//     while (const SessionEvent* event = session.next()) { events.take(*event); ... }
//     events.sendCommand(player, OpenDoor{door});
//
// Who plays alone is the host, with a session or without one: what is sent is handled at once, within the
// call, and the game is written once.
//
// Who enters later does not hear of what has already happened: what must still be seen then is a component.
// And an event can arrive before the entity it speaks of, which WorldGuest::entityOf does not find yet: one
// about something that has just appeared, or that ends, carries its position too.
class SharedEvents
{
public:
    // `handle` runs on the host. The player is one of the computer that has sent the command: nobody can send
    // one for somebody else. What is in the command is still only what that computer says: whether the door
    // is near enough, the host checks.
    template <typename Command>
    void addCommand(std::function<void(PlayerId, const Command&)> handle,
                    Delivery delivery = Delivery::Reliable)
    {
        add(std::make_unique<Typed<Command>>(Kind::Command, delivery, std::move(handle)));
    }
    // `handle` runs on every computer, the host's too.
    template <typename Event>
    void addEvent(std::function<void(const Event&)> handle, Delivery delivery = Delivery::Reliable)
    {
        add(std::make_unique<Typed<Event>>(Kind::Event, delivery,
                                           [handle = std::move(handle)](PlayerId, const Event& event)
                                           { handle(event); }));
    }

    // Of all of them, and of their order: for SessionDesc::contentHash, with SharedTypes::hash.
    [[nodiscard]] u64 hash() const;

    // nullptr to play alone. It must outlive this object, or be taken away first.
    void setSession(Session* session) { m_session = session; }

    // `player` is one of this computer. false when it has not left: this computer is not in the session yet,
    // or too much is already waiting.
    template <typename Command>
    bool sendCommand(PlayerId player, const Command& command)
    {
        return send(Kind::Command, typeOf<Command>(), player, PeerId::None, &command);
    }
    // Only the host: see isHost.
    template <typename Event>
    void sendEvent(const Event& event)
    {
        send(Kind::Event, typeOf<Event>(), PlayerId::None, PeerId::None, &event);
    }
    // To one computer alone, which can be the host's.
    template <typename Event>
    void sendEventTo(PeerId peer, const Event& event)
    {
        KAY_ASSERT_MSG(peer != PeerId::None, "An event to nobody");
        send(Kind::Event, typeOf<Event>(), PlayerId::None, peer, &event);
    }

    // True when this computer decides: it hosts, or plays alone.
    [[nodiscard]] bool isHost() const { return m_session == nullptr || m_session->isHost(); }

    // Every event of the session passes here. True when it was one of these.
    bool take(const SessionEvent& event);

private:
    enum class Kind : u8
    {
        Command,
        Event,
    };
    struct Message
    {
        Message(Kind ofKind, Delivery by, const TypeInfo& type) : kind(ofKind), delivery(by), info(&type) {}
        virtual ~Message() = default;
        Message(const Message&) = delete;
        Message& operator=(const Message&) = delete;
        virtual void handle(PlayerId player, const void* value) = 0;
        // false for bytes that are not one of these.
        virtual bool read(BitReader& reader, PlayerId player) = 0;

        Kind kind;
        Delivery delivery;
        const TypeInfo* info;
    };
    template <typename T>
    struct Typed final : Message
    {
        Typed(Kind ofKind, Delivery by, std::function<void(PlayerId, const T&)> function)
            : Message(ofKind, by, typeOf<T>()), m_handle(std::move(function))
        {
        }
        void handle(PlayerId player, const void* value) override
        {
            m_handle(player, *static_cast<const T*>(value));
        }
        bool read(BitReader& reader, PlayerId player) override
        {
            T value{};
            readValue(reader, value);
            if (!reader.isDone())
            {
                return false;
            }
            m_handle(player, value);
            return true;
        }

        std::function<void(PlayerId, const T&)> m_handle;
    };

    void add(std::unique_ptr<Message> message);
    // To `peer`, or to everybody when it is None.
    bool send(Kind kind, const TypeInfo& type, PlayerId player, PeerId peer, const void* value);
    [[nodiscard]] u32 indexBits() const;
    [[nodiscard]] bool read(const SessionEvent& event);

    Session* m_session = nullptr;
    std::vector<std::unique_ptr<Message>> m_messages;
    std::vector<std::byte> m_bytes;
};

} // namespace kay::net
