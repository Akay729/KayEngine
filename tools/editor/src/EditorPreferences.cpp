// SPDX-License-Identifier: MIT
#include "EditorPreferences.h"

#include <optional>

#include "kay/core/Log.h"
#include "kay/io/FileSystem.h"
#include "kay/io/Json.h"
#include "kay/io/Serialize.h"

namespace kay::editor
{

KAY_REFLECT_ENUM(BakeQuality, "editor.BakeQuality", KAY_ENUM_VALUE(Preview, "preview"),
                 KAY_ENUM_VALUE(Medium, "medium"), KAY_ENUM_VALUE(Final, "final"))

KAY_REFLECT(GizmoSettings, "editor.Gizmo", 1,
            KAY_FIELD(local, .description = "Along the axes of the node, and not those of the world"),
            KAY_FIELD(snap, .description = "By whole steps"),
            KAY_FIELD(translateStep, .description = "A step of a movement", .unit = "m", .min = 0.001,
                      .max = 100.0),
            KAY_FIELD(rotateStep, .description = "A step of a rotation", .unit = "deg", .min = 0.1,
                      .max = 180.0),
            KAY_FIELD(scaleStep, .description = "A step of a scale", .min = 0.001, .max = 10.0))

KAY_REFLECT(EditorPreferences, "editor.Preferences", 1,
            KAY_FIELD(lastLevel, .description = "The level that was open last"),
            KAY_FIELD(gizmo, .description = "How the gizmo moves things"),
            KAY_FIELD(markers, .description = "Shows where the lights and the empty nodes are"),
            KAY_FIELD(probes, .description = "Shows the light probes around the camera"),
            KAY_FIELD(reflections, .description = "Shows the reflection probes and their boxes"),
            KAY_FIELD(playFromCamera, .description = "Who plays starts where the camera of the editor is"),
            KAY_FIELD(bakeQuality, .description = "How much kay-bake works on the lightmaps"))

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
