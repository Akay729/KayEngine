// SPDX-License-Identifier: MIT
#include "kay/platform/FileDialog.h"

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_video.h>

#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/platform/Window.h"

namespace kay::platform
{

// SDL answers from the thread that it likes, perhaps when the FileDialog is not there any more.
struct FileDialog::State
{
    // What SDL reads until it answers.
    std::string filterName;
    std::string filterExtension;
    std::string location;
    SDL_DialogFileFilter filter{};

    std::mutex mutex; // of what follows
    std::optional<FileDialogResult> result;

    // `user` is a std::shared_ptr<State> on the heap, which ends here: SDL calls it once.
    static void SDLCALL onAnswer(void* user, const char* const* files, int filterIndex);
};

void SDLCALL FileDialog::State::onAnswer(void* user, const char* const* files, int /*filterIndex*/)
{
    const std::unique_ptr<std::shared_ptr<State>> state(static_cast<std::shared_ptr<State>*>(user));
    FileDialogResult result;
    if (files == nullptr)
    {
        logError("Cannot show a dialog to choose a file: {}", SDL_GetError());
        result.failed = true;
    }
    else if (*files != nullptr)
    {
        const std::string chosen = *files;
        result.path = std::filesystem::path(std::u8string(chosen.begin(), chosen.end()));
    }
    const std::scoped_lock lock((*state)->mutex);
    (*state)->result = std::move(result);
}

FileDialog::FileDialog() = default;
FileDialog::~FileDialog() = default;
FileDialog::FileDialog(FileDialog&& other) noexcept = default;
FileDialog& FileDialog::operator=(FileDialog&& other) noexcept = default;

void FileDialog::show(const Window& window, const FileDialogDesc& desc)
{
    KAY_ASSERT_MSG(!isOpen(), "FileDialog::show while the dialog is open");
    m_state = std::make_shared<State>();
    State& state = *m_state;
    state.filterName = desc.filterName;
    state.filterExtension = desc.filterExtension;
    state.location = toUtf8String(desc.location);
    state.filter = {state.filterName.c_str(), state.filterExtension.c_str()};
    const SDL_DialogFileFilter* const filters = state.filterExtension.empty() ? nullptr : &state.filter;
    const int filterCount = filters != nullptr ? 1 : 0;
    const char* const location = state.location.empty() ? nullptr : state.location.c_str();

    SDL_Window* const sdlWindow = SDL_GetWindowFromID(window.id());
    // onAnswer takes it over: SDL always calls it, on a failure too.
    auto* const user = std::make_unique<std::shared_ptr<State>>(m_state).release();
    if (desc.kind == FileDialogKind::Open)
    {
        SDL_ShowOpenFileDialog(&State::onAnswer, user, sdlWindow, filters, filterCount, location, false);
    }
    else
    {
        SDL_ShowSaveFileDialog(&State::onAnswer, user, sdlWindow, filters, filterCount, location);
    }
}

bool FileDialog::isOpen() const
{
    return m_state != nullptr;
}

std::optional<FileDialogResult> FileDialog::takeResult()
{
    if (!m_state)
    {
        return std::nullopt;
    }
    std::optional<FileDialogResult> result;
    {
        const std::scoped_lock lock(m_state->mutex);
        result = std::move(m_state->result);
    }
    if (result)
    {
        m_state.reset();
    }
    return result;
}

} // namespace kay::platform
