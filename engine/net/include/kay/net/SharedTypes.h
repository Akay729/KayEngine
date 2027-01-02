// SPDX-License-Identifier: MIT
#pragma once

#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "kay/core/Assert.h"
#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/scene/World.h"

namespace kay::net
{

// An entity that every computer of a session has, by the same number. 0 is none. A component or an event that
// speaks of an entity holds one of these, never a scene::Entity, which is of one computer.
struct SharedId
{
    u32 number = 0;

    [[nodiscard]] bool isValid() const { return number != 0; }
    friend bool operator==(SharedId, SharedId) = default;
};
KAY_DESCRIBED(SharedId);

// On every shared entity.
struct Shared
{
    SharedId id;
};

// A type of component that the host shares, whatever it is. Who uses the module writes none: SharedTypes
// makes them.
class SharedType
{
public:
    explicit SharedType(const TypeInfo& info);
    virtual ~SharedType() = default;
    SharedType(const SharedType&) = delete;
    SharedType& operator=(const SharedType&) = delete;

    // Of what travels.
    [[nodiscard]] const TypeInfo& info() const { return *m_info; }
    // Those that travel, kMaxFields at most: each on its own, when it changes.
    [[nodiscard]] std::span<const FieldInfo* const> fields() const { return m_fields; }
    static constexpr usize kMaxFields = 32;

    // What travels of the component of `entity`, valid until the next call; nullptr when it has none.
    [[nodiscard]] virtual const void* read(const scene::World& world, scene::Entity entity) = 0;
    virtual void write(scene::World& world, scene::Entity entity, const void* value) = 0;
    virtual void remove(scene::World& world, scene::Entity entity) = 0;

    // What a guest has received of each entity, by a number of its own: the fields that do not arrive are
    // those of before.
    [[nodiscard]] virtual void* received(u32 index) = 0;
    virtual void resetReceived(u32 index) = 0;
    // To read what arrived too late.
    [[nodiscard]] virtual void* scratch() = 0;

private:
    const TypeInfo* m_info;
    std::vector<const FieldInfo*> m_fields;
};

// The components of a game that its session shares. The host and its guests add the same ones, in the same
// order.
//
//     SharedTypes types;
//     types.add<Health>(); // described with KAY_REFLECT, and registered in the world
//     // Part of a component, or one that has no description of its own:
//     types.add<Motion, math::Pose>([](const scene::World&, scene::Entity, const Motion& motion)
//                                   { return std::optional(motion.current()); },
//                                   [](scene::World& world, scene::Entity entity, const math::Pose& pose) {
//                                   ... });
//
// What of a field does not concern the others has FieldFlags::Local, and the precision of a number is its
// FieldMeta::step.
class SharedTypes
{
public:
    static constexpr usize kMaxTypes = 64;

    template <typename Component>
    void add()
    {
        add<Component, Component>([](const scene::World&, scene::Entity, const Component& component)
                                  { return &component; },
                                  [](scene::World& world, scene::Entity entity, const Component& value)
                                  {
                                      if (Component* const there = world.get<Component>(entity))
                                      {
                                          *there = value;
                                      }
                                      else
                                      {
                                          world.add(entity, value);
                                      }
                                  });
    }

    // `read` gives a std::optional<Value>, empty when this entity does not share it, or a const Value*.
    // `write` gives the component to the entity, or changes the one it has.
    template <typename Component, typename Value, typename Read, typename Write>
    void add(Read read, Write write)
    {
        KAY_ASSERT_MSG(m_types.size() < kMaxTypes, "Too many shared types");
        m_types.push_back(
            std::make_unique<Typed<Component, Value, Read, Write>>(std::move(read), std::move(write)));
    }

    [[nodiscard]] std::span<const std::unique_ptr<SharedType>> types() const { return m_types; }
    // On a guest, within a `write`: the moment of the host's game that the value is of (WorldHost::update).
    [[nodiscard]] u32 moment() const { return m_moment; }
    void setMoment(u32 moment) { m_moment = moment; }

    // Of all the types, and of their order: for SessionDesc::contentHash, so that only who shares the same
    // enters.
    [[nodiscard]] u64 hash() const;

private:
    template <typename Component, typename Value, typename Read, typename Write>
    class Typed final : public SharedType
    {
    public:
        Typed(Read read, Write write)
            : SharedType(typeOf<Value>()), m_read(std::move(read)), m_write(std::move(write))
        {
        }
        const void* read(const scene::World& world, scene::Entity entity) override
        {
            const Component* const component = world.get<Component>(entity);
            if (component == nullptr)
            {
                return nullptr;
            }
            if constexpr (std::is_pointer_v<std::invoke_result_t<Read&, const scene::World&, scene::Entity,
                                                                 const Component&>>)
            {
                return m_read(world, entity, *component);
            }
            else
            {
                m_value = m_read(world, entity, *component);
                return m_value ? &*m_value : nullptr;
            }
        }
        void write(scene::World& world, scene::Entity entity, const void* value) override
        {
            m_write(world, entity, *static_cast<const Value*>(value));
        }
        void remove(scene::World& world, scene::Entity entity) override { world.remove<Component>(entity); }
        void* received(u32 index) override
        {
            if (index >= m_received.size())
            {
                m_received.resize(usize{index} + 1);
            }
            return &m_received[index];
        }
        void resetReceived(u32 index) override
        {
            if (index < m_received.size())
            {
                m_received[index] = Value{};
            }
        }
        void* scratch() override { return &m_scratch; }

    private:
        Read m_read;
        Write m_write;
        std::optional<Value> m_value;
        std::vector<Value> m_received;
        Value m_scratch{};
    };

    std::vector<std::unique_ptr<SharedType>> m_types;
    u32 m_moment = 0;
};

} // namespace kay::net
