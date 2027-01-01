// SPDX-License-Identifier: MIT
#include "EditorCommand.h"

#include <utility>

namespace kay::editor
{

EditorCommand::EditorCommand(std::string name, const scene::Level& before, const scene::Level& after,
                             std::string mergeKey)
    : m_name(std::move(name)), m_mergeKey(std::move(mergeKey)), m_models(before.models, after.models),
      m_nodes(before.nodes, after.nodes)
{
}

void EditorCommand::apply(scene::Level& level) const
{
    m_models.apply(level.models);
    m_nodes.apply(level.nodes);
}

void EditorCommand::revert(scene::Level& level) const
{
    m_models.revert(level.models);
    m_nodes.revert(level.nodes);
}

bool EditorCommand::merge(const EditorCommand& next)
{
    const auto keepsSizes = [](const EditorCommand& command)
    {
        return command.m_models.keepsSize() && command.m_nodes.keepsSize();
    };
    if (m_mergeKey.empty() || m_mergeKey != next.m_mergeKey || !keepsSizes(*this) || !keepsSizes(next))
    {
        return false;
    }
    m_models.merge(next.m_models);
    m_nodes.merge(next.m_nodes);
    return true;
}

bool EditorCommand::isEmpty() const
{
    return m_models.isEmpty() && m_nodes.isEmpty();
}

usize EditorCommand::systemMemoryBytes() const
{
    return sizeof(EditorCommand) + m_name.capacity() + m_mergeKey.capacity() +
           m_models.systemMemoryBytes([](const scene::LevelModel& model)
                                      { return sizeof(model) + model.path.capacity(); }) +
           m_nodes.systemMemoryBytes(
               [](const scene::LevelNode& node)
               {
                   return sizeof(node) + node.name.capacity() +
                          (node.light ? node.light->name.capacity() : 0);
               });
}

} // namespace kay::editor
