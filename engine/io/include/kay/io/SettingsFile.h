// SPDX-License-Identifier: MIT
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "kay/core/CVar.h"
#include "kay/core/Types.h"
#include "kay/io/FileSystem.h"

namespace kay::io
{

// A variable that the user has changed, with its value as one types it in the console ("on", "0.5", "msaa");
// a text without quotes around it.
struct SavedVariable
{
    std::string name;
    std::string value;
};

struct SettingsFileDesc
{
    // In a mount that can be written, such as "user:/settings.json".
    std::string path;
    // Written in the file. The program raises it when a file of before would be read wrong: a variable with
    // another name, or whose values mean something else.
    u32 version = 1;
    // Turns the variables of an older file into those of `version`. `from` is the version of the file.
    // Without it they are read as they are.
    std::function<void(std::vector<SavedVariable>& variables, u32 from)> upgrade;
};

// Remembers the variables with CVarFlags::Saved from a run to the next, in a JSON file (Serialize.h):
//
//     { "$type": "io.SavedSettings", "$version": 2, "program": 1,
//       "variables": [ { "name": "r.antiAliasing", "value": "msaa" }, { "name": "r.vsync", "value": "off" } ]
//       }
//
// "program" is SettingsFileDesc::version. The files of before v0.3, where "variables" was an object, are read
// too, and written again in this form.
//
// Only what the user has chosen is there: not the variables at their default, which follow the engine when it
// changes them, nor what the command line sets for a single run (ignoreChanges).
//
//     SettingsFile settingsFile(files, variables, {"user:/settings.json"});
//     settingsFile.load();
//     applyCommandLine(variables);
//     settingsFile.ignoreChanges();
//     while (running) { ...; settingsFile.update(monotonicNanoseconds()); }
//     settingsFile.save();
//
// For the thread that uses the variables. The file system and the registry must outlive it.
class SettingsFile
{
public:
    // How long update waits after the last change, so that dragging a slider writes the file once.
    static constexpr u64 kSaveDelayNs = 1'000'000'000;
    // How often update looks for changes.
    static constexpr u64 kCheckIntervalNs = 250'000'000;

    SettingsFile(const FileSystem& files, CVarRegistry& variables, SettingsFileDesc desc);
    ~SettingsFile() = default;
    SettingsFile(const SettingsFile&) = delete;
    SettingsFile& operator=(const SettingsFile&) = delete;
    SettingsFile(SettingsFile&&) = delete;
    SettingsFile& operator=(SettingsFile&&) = delete;

    // Gives the variables the values of the file, after every variable is registered. Without a file nothing
    // changes. A file that is damaged, or of a version newer than the program's, is not read: it stays beside
    // the new one with ".bad" after its name. A variable that is unknown, or a value that it does not take,
    // is ignored. All this is a warning in the log, never a failure.
    void load();
    // The values of the variables now are not a choice of the user: the changes since `load` are not saved,
    // unless the user makes others.
    void ignoreChanges();
    // Once per frame: writes the file some time after a change. `nowNanoseconds` is monotonicNanoseconds().
    void update(u64 nowNanoseconds);
    // Writes the file now, if there is something new in it. At the end of the program. False (logged) when
    // the file cannot be written.
    bool save();

private:
    // Compares the variables with m_seen and puts those that changed into m_saved. True when some did.
    bool collectChanges();
    bool write();
    // Writes `text`, what the file held, beside it. False (logged) when it cannot.
    bool keepAsBad(const std::string& text) const;

    const FileSystem& m_files;
    CVarRegistry& m_variables;
    SettingsFileDesc m_desc;
    std::map<std::string, std::string> m_saved; // the values of the file, as it is or will be
    std::map<std::string, CVarValue> m_seen;    // the values at the last look
    bool m_unsaved = false;                     // m_saved is newer than the file
    bool m_waiting = false;                     // update will write it, kSaveDelayNs after m_changedAt
    u64 m_changedAt = 0;
    u64 m_checkedAt = 0;
};

} // namespace kay::io
