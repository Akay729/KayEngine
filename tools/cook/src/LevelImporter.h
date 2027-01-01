// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <string>

namespace kay::cook
{

struct LevelImportOptions
{
    std::filesystem::path contentFolder;
    std::string scene; // a .gltf or a .glb inside the content folder, with "/": "scenes/room.glb"
    std::string level; // the file to write, in the same way; empty: "levels/<name of the scene>.level.json"
    bool replace = false; // the level that is there already, with the changes that somebody has made to it
};

// Makes a level of what a glTF file places (import::levelFromScene), with the settings of its .meta and with
// the lights of the file beside it, if it has one (import::kLightsFileSuffix). The glTF file stays the model
// of the level: the next changes to its meshes and its materials arrive there, those to its nodes do not.
// False, after logging why.
[[nodiscard]] bool importLevel(const LevelImportOptions& options);

} // namespace kay::cook
