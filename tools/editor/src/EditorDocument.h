// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <string>

#include "CommandHistory.h"
#include "kay/core/Types.h"
#include "kay/scene/Level.h"

namespace kay::editor
{

// The level that is being edited, and its file, the source that people keep (<name>.level.json).
class EditorDocument
{
public:
    // An empty level, without a file.
    void create();
    // Reads a level. False, after logging why, when it cannot: then the one of before stays.
    [[nodiscard]] bool open(const std::filesystem::path& file);
    // Writes the level in its file (hasFile; assert), or in another one, which becomes its own: without the
    // suffix of the levels (scene::kLevelFileSuffix) it gets it. The file changes all at once or not at all.
    // False, after logging why, when it cannot be written.
    [[nodiscard]] bool save();
    [[nodiscard]] bool saveAs(const std::filesystem::path& file);

    // Makes of the level `next`, a copy of it that has been changed, as a step that one can take back. `name`
    // tells the user what it does, and steps in a row with the same `mergeKey` are one: see EditorCommand.
    // False, after logging why, when `next` has a problem (scene::findProblem): then nothing changes.
    bool change(const scene::Level& next, std::string name, std::string mergeKey = {});
    // Takes back the last step, or does it again. False when there is none.
    bool undo() { return m_history.undo(m_level); }
    bool redo() { return m_history.redo(m_level); }
    [[nodiscard]] const CommandHistory& history() const { return m_history; }
    // Whether the level is not the one of its file any more; for a new one, whether there is something.
    [[nodiscard]] bool isModified() const { return m_history.isModified(); }

    [[nodiscard]] const scene::Level& level() const { return m_level; }
    [[nodiscard]] bool hasFile() const { return !m_file.empty(); }
    [[nodiscard]] const std::filesystem::path& file() const { return m_file; }
    // For people: the name of the file without its suffix, or "Untitled".
    [[nodiscard]] std::string name() const;
    // Another number each time that another level takes the place of this one.
    [[nodiscard]] u32 generation() const { return m_generation; }

private:
    scene::Level m_level;
    std::filesystem::path m_file;
    CommandHistory m_history;
    u32 m_generation = 0;
};

} // namespace kay::editor
