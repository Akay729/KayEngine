// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kay/core/Types.h"
#include "kay/game/ActionMap.h"
#include "kay/game/InputBinding.h"
#include "kay/io/FileSystem.h"

namespace kay::game
{

struct BindingsFileDesc
{
    // The bindings that come with the game: "content:/input/default.json".
    std::string defaults;
    // Those that the player has changed, in a mount that can be written: "user:/input.json". Empty: they are
    // neither read nor remembered.
    std::string user;
};

// The bindings of the actions of a map, in two JSON files of the same form (InputBinding has the texts):
//
//     { "version": 1, "contexts": { "camera": { "Move": ["A,D,S,W", "Gamepad.LeftStick"] } } }
//
// The defaults have every action, an empty list for one that nothing moves. The file of the player has only
// the actions whose bindings are not the default ones: the others follow the game when it changes them.
//
// The file system and the map must outlive it.
class BindingsFile
{
public:
    static constexpr u32 kVersion = 1;

    BindingsFile(const io::FileSystem& files, ActionMap& actions, BindingsFileDesc desc);

    // Binds every action of the map, which must all be there already. False when the defaults cannot be read,
    // name something that the map does not have, or leave an action out: a mistake of who makes the game,
    // with every one of them in the log as an Error. What is wrong in the file of the player is a warning,
    // and those actions keep the default; a file that cannot be understood stays beside the new one with
    // ".bad" after its name.
    [[nodiscard]] bool load();

    // The player's choice: changes the bindings of an action, as ActionMap::setBindings, and writes the file.
    void setBindings(ActionId action, std::vector<InputBinding> bindings);
    // Gives an action, or all of them, the default bindings again.
    void reset(ActionId action);
    void resetAll();
    // Whether the bindings are not the default ones.
    [[nodiscard]] bool isChanged(ActionId action) const;

private:
    // Of each action of the map; nullopt for those that the file does not have.
    using Bindings = std::vector<std::optional<std::vector<InputBinding>>>;

    enum class Reading : u8
    {
        Failed,     // the file is not one of bindings: nothing was read
        WithFaults, // some actions are missing from what was read
        Complete,
    };

    // Reads `text`, the file at `path`. What is wrong in it is an Error, or a warning in that of the player.
    [[nodiscard]] Reading read(const std::string& text, const std::string& path, bool isUser,
                               Bindings& bindings) const;
    void loadUser();
    // Writes the file of the player, when it is remembered; a failure is in the log.
    void save() const;

    const io::FileSystem& m_files;
    ActionMap& m_actions;
    BindingsFileDesc m_desc;
    std::vector<std::vector<InputBinding>> m_defaults; // of each action
};

} // namespace kay::game
