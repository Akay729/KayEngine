// SPDX-License-Identifier: MIT
#include "EditorDocument.h"

#include <optional>
#include <span>
#include <string_view>
#include <utility>

#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"

namespace kay::editor
{

void EditorDocument::create()
{
    m_level = {};
    m_file.clear();
    ++m_generation;
}

bool EditorDocument::open(const std::filesystem::path& file)
{
    const std::optional<std::string> text = readTextFile(file);
    if (!text)
    {
        return false; // already logged why
    }
    std::optional<scene::Level> level = scene::levelFromText(*text, toUtf8String(file));
    if (!level)
    {
        return false; // already logged why
    }
    m_level = std::move(*level);
    m_file = file;
    ++m_generation;
    logInfo("Level '{}': {} nodes, {} cells", name(), m_level.nodes.size(), m_level.cells.size());
    return true;
}

bool EditorDocument::save()
{
    KAY_ASSERT_MSG(hasFile(), "EditorDocument::save of a level without a file");
    return saveAs(m_file);
}

bool EditorDocument::saveAs(const std::filesystem::path& file)
{
    const std::optional<std::string> text = scene::levelToText(m_level);
    if (!text)
    {
        return false; // already logged why
    }
    std::filesystem::path path = file;
    if (!toUtf8String(path.filename()).ends_with(scene::kLevelFileSuffix))
    {
        path += scene::kLevelFileSuffix;
    }
    if (!replaceBinaryFile(path, std::as_bytes(std::span(*text))))
    {
        return false; // already logged why
    }
    m_file = std::move(path);
    logInfo("Level saved in {}", toUtf8String(m_file));
    return true;
}

void EditorDocument::setPoses(std::span<const NodePose> poses)
{
    for (const NodePose& moved : poses)
    {
        if (const std::optional<usize> index = scene::findNode(m_level, moved.node))
        {
            m_level.nodes[*index].setPose(moved.pose);
        }
    }
}

std::string EditorDocument::name() const
{
    if (!hasFile())
    {
        return "Untitled";
    }
    std::string name = toUtf8String(m_file.filename());
    if (name.ends_with(scene::kLevelFileSuffix))
    {
        name.resize(name.size() - scene::kLevelFileSuffix.size());
    }
    return name;
}

} // namespace kay::editor
