// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <string_view>

#include "Gizmo.h"
#include "kay/core/Reflection.h"
#include "kay/core/Types.h"

namespace kay::io
{
class FileSystem;
} // namespace kay::io

namespace kay::editor
{

// How many samples kay-bake takes for each texel of the lightmaps: four times as many take four times as
// long.
enum class BakeQuality : u8
{
    Preview, // where the light goes, with stains
    Medium,  // a few faint stains on narrow surfaces
    Final,   // for the game
};

// What the editor remembers of who uses it, from a run to the next. Where the windows are is in a file of
// ImGui's.
struct EditorPreferences
{
    std::string lastLevel; // its file on the disk, in UTF-8; empty: none
    GizmoSettings gizmo;
    bool markers = true;      // in the 3D view, where the nodes without a mesh are
    bool probes = false;      // there too, the light probes that kay-bake has computed
    bool reflections = false; // and the reflection probes that it has drawn, with their boxes
    // Who plays starts where the camera of the editor is, and not where the level says.
    bool playFromCamera = false;
    BakeQuality bakeQuality = BakeQuality::Medium;

    [[nodiscard]] bool operator==(const EditorPreferences& other) const = default;
};

KAY_DESCRIBED(BakeQuality);
KAY_DESCRIBED(GizmoSettings);
KAY_DESCRIBED(EditorPreferences);

// Those in the file `path`, such as "user:/editor.json". Without a file, or with one that cannot be read,
// which is a warning, they are the defaults.
[[nodiscard]] EditorPreferences loadPreferences(const io::FileSystem& files, std::string_view path);
// False, after logging why, when the file cannot be written.
bool savePreferences(const io::FileSystem& files, std::string_view path,
                     const EditorPreferences& preferences);

} // namespace kay::editor
