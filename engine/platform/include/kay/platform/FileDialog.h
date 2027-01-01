// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "kay/core/Types.h"

namespace kay::platform
{

class Window;

enum class FileDialogKind : u8
{
    Open, // a file that is there
    Save, // a file to write; the dialog asks before giving one that is there already
};

struct FileDialogDesc
{
    FileDialogKind kind = FileDialogKind::Open;
    // The files to show: their name for people, such as "Levels", and the end of their names after the dot,
    // "level.json". An empty extension shows them all. The user can choose another one all the same.
    std::string filterName;
    std::string filterExtension;
    // Where it starts: a folder, or a file to begin with its name. Empty: where the system wants.
    std::filesystem::path location;
};

struct FileDialogResult
{
    std::filesystem::path path; // empty: the user has chosen nothing, or there is no dialog to ask with
    bool failed = false;        // the dialog could not be shown: the log says why
};

// The system's own window to choose a file with. The program goes on while it is open, and asks once per
// frame whether the user has chosen:
//
//     FileDialog dialog;
//     dialog.show(window, {FileDialogKind::Open, "Levels", "level.json", folder});
//     // every frame, after Platform::pumpEvents, which the dialog needs to work:
//     if (const std::optional<FileDialogResult> result = dialog.takeResult()) { ... }
//
// Main thread only. The window must outlive the dialog that is open over it.
class FileDialog
{
public:
    FileDialog();
    // One that is open stays on the screen: what the user chooses there is lost.
    ~FileDialog();
    FileDialog(FileDialog&& other) noexcept;
    FileDialog& operator=(FileDialog&& other) noexcept;
    FileDialog(const FileDialog&) = delete;
    FileDialog& operator=(const FileDialog&) = delete;

    // Opens it over `window`. Not while another is open (isOpen; assert).
    void show(const Window& window, const FileDialogDesc& desc);
    // From `show` until takeResult has given the result.
    [[nodiscard]] bool isOpen() const;
    // What the user has chosen, once; nullopt until then.
    [[nodiscard]] std::optional<FileDialogResult> takeResult();

private:
    struct State;

    std::shared_ptr<State> m_state; // shared with the system, which answers when it wants; null: none open
};

} // namespace kay::platform
