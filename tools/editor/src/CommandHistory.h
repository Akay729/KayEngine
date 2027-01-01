// SPDX-License-Identifier: MIT
#pragma once

#include <deque>
#include <optional>
#include <string>

#include "EditorCommand.h"
#include "kay/core/Types.h"
#include "kay/scene/Level.h"

namespace kay::editor
{

// The steps of the work on a level, in order: those that have been done, which one can take back, and those
// that have been taken back, which one can do again until something else is done. As many as there are, up to
// a limit on their memory: beyond it, the oldest ones are forgotten.
class CommandHistory
{
public:
    static constexpr usize kDefaultMemoryLimit = usize{64} * 1024 * 1024;

    explicit CommandHistory(usize memoryLimit = kDefaultMemoryLimit) : m_memoryLimit(memoryLimit) {}

    // Keeps a step that has just been done. Those that had been taken back are forgotten. It becomes one with
    // the step before it when they go together (EditorCommand::merge) and the level has not been saved in
    // between.
    void add(EditorCommand command);

    [[nodiscard]] bool canUndo() const { return m_done > 0; }
    [[nodiscard]] bool canRedo() const { return m_done < m_commands.size(); }
    // False, and nothing happens, when there is no such step.
    bool undo(scene::Level& level);
    bool redo(scene::Level& level);
    // For the menu: what undo and redo would work on; empty for nothing.
    [[nodiscard]] std::string undoName() const;
    [[nodiscard]] std::string redoName() const;

    // The level is in its file as it is now.
    void markSaved() { m_saved = m_done; }
    // Whether it is not.
    [[nodiscard]] bool isModified() const { return m_saved != m_done; }

    void clear();
    [[nodiscard]] usize size() const { return m_commands.size(); }
    [[nodiscard]] usize systemMemoryBytes() const;

private:
    std::deque<EditorCommand> m_commands;
    usize m_done = 0;                 // the first ones, which are in the level
    std::optional<usize> m_saved = 0; // m_done when it was saved; nullopt: no step leads there any more
    usize m_memoryLimit;
};

} // namespace kay::editor
