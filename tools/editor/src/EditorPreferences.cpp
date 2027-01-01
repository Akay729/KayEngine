// SPDX-License-Identifier: MIT
#include "EditorPreferences.h"

#include <optional>

#include "kay/core/Log.h"
#include "kay/io/FileSystem.h"
#include "kay/io/Json.h"
#include "kay/io/Serialize.h"

namespace kay::editor
{

KAY_REFLECT(EditorPreferences, "editor.Preferences", 1,
            KAY_FIELD(lastLevel, .description = "The level that was open last"))

EditorPreferences loadPreferences(const io::FileSystem& files, std::string_view path)
{
    if (!files.info(path))
    {
        return {}; // nobody has used the editor yet
    }
    const std::optional<std::string> text = files.readText(path);
    const std::optional<io::Json> json = text ? io::Json::parse(*text, path) : std::nullopt;
    std::optional<EditorPreferences> preferences;
    if (json)
    {
        io::JsonReadOptions options;
        options.failures = LogLevel::Warn;
        preferences = io::fromJson<EditorPreferences>(*json, path, options);
    }
    return preferences.value_or(EditorPreferences{});
}

bool savePreferences(const io::FileSystem& files, std::string_view path, const EditorPreferences& preferences)
{
    const std::optional<std::string> text = io::toJson(preferences).toText();
    return text && files.writeTextAtomic(path, *text);
}

} // namespace kay::editor
