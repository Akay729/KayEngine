// SPDX-License-Identifier: MIT
#include "CommandHistory.h"

#include <utility>

namespace kay::editor
{

void CommandHistory::add(EditorCommand command)
{
    if (command.isEmpty())
    {
        return;
    }
    if (canRedo())
    {
        m_commands.erase(m_commands.begin() + static_cast<std::ptrdiff_t>(m_done), m_commands.end());
        if (m_saved && *m_saved > m_done)
        {
            m_saved.reset();
        }
    }
    if (canUndo() && m_saved != m_done && m_commands.back().merge(command))
    {
        if (m_commands.back().isEmpty()) // back where it was
        {
            m_commands.pop_back();
            --m_done;
        }
        return;
    }
    m_commands.push_back(std::move(command));
    ++m_done;

    usize bytes = systemMemoryBytes();
    while (bytes > m_memoryLimit && m_commands.size() > 1)
    {
        bytes -= m_commands.front().systemMemoryBytes();
        m_commands.pop_front();
        --m_done;
        m_saved = m_saved && *m_saved > 0 ? std::optional(*m_saved - 1) : std::nullopt;
    }
}

bool CommandHistory::undo(scene::Level& level)
{
    if (!canUndo())
    {
        return false;
    }
    --m_done;
    m_commands[m_done].revert(level);
    return true;
}

bool CommandHistory::redo(scene::Level& level)
{
    if (!canRedo())
    {
        return false;
    }
    m_commands[m_done].apply(level);
    ++m_done;
    return true;
}

std::string CommandHistory::undoName() const
{
    return canUndo() ? m_commands[m_done - 1].name() : std::string();
}

std::string CommandHistory::redoName() const
{
    return canRedo() ? m_commands[m_done].name() : std::string();
}

void CommandHistory::clear()
{
    m_commands.clear();
    m_done = 0;
    m_saved = 0;
}

usize CommandHistory::systemMemoryBytes() const
{
    usize bytes = 0;
    for (const EditorCommand& command : m_commands)
    {
        bytes += command.systemMemoryBytes();
    }
    return bytes;
}

} // namespace kay::editor
