// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <span>
#include <string>

#include "NodeMove.h"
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

    // Puts nodes elsewhere.
    void setPoses(std::span<const NodePose> poses);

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
    u32 m_generation = 0;
};

} // namespace kay::editor
