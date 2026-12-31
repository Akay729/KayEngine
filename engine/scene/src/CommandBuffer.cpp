// SPDX-License-Identifier: MIT
#include "kay/scene/CommandBuffer.h"

#include "kay/core/Profile.h"

namespace kay::scene
{

CommandBuffer::~CommandBuffer()
{
    for (const Command& command : m_commands)
    {
        command.run(nullptr, command.target, command.stored);
    }
}

void CommandBuffer::destroy(Entity entity)
{
    m_commands.push_back({[](World* world, Entity target, void* /*stored*/)
                          {
                              if (world != nullptr)
                              {
                                  world->destroy(target);
                              }
                          },
                          entity, nullptr});
}

void CommandBuffer::setParent(Entity child, Entity parent)
{
    m_commands.push_back({[](World* world, Entity target, void* stored)
                          {
                              const Entity newParent = *static_cast<const Entity*>(stored);
                              if (world != nullptr && world->isAlive(target) &&
                                  (!newParent.isValid() || world->isAlive(newParent)))
                              {
                                  world->setParent(target, newParent);
                              }
                          },
                          child, m_values.create<Entity>(parent)});
}

void CommandBuffer::apply()
{
    KAY_PROFILE_ZONE("Apply commands");
    m_world->checkNoQuery();
    m_world->createReserved();
    for (const Command& command : m_commands)
    {
        command.run(m_world, command.target, command.stored);
    }
    m_commands.clear();
    m_values.reset();
}

} // namespace kay::scene
