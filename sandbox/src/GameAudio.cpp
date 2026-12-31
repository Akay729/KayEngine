// SPDX-License-Identifier: MIT
#include "GameAudio.h"

#include <format>
#include <string>
#include <utility>

#include <imgui.h>

#include "kay/audio/Bus.h"
#include "kay/audio/SoundData.h"

namespace kay::sandbox
{
namespace
{

constexpr std::string_view kSoundFolder = "content:/sounds/";
constexpr std::string_view kTestSound = "bell.wav";

} // namespace

void GameAudio::registerCVars(CVarRegistry& registry)
{
    audio::registerCVars(registry, m_settings);
}

bool GameAudio::start(const io::FileSystem& files, bool silent, std::string_view playedFirst)
{
    m_mixer = audio::Mixer::create();
    if (!m_mixer)
    {
        return false; // already logged why, here and below
    }
    std::optional<audio::SoundData> test =
        audio::loadSound(files, std::format("{}{}", kSoundFolder, kTestSound));
    if (!test)
    {
        return false;
    }
    m_testSound = m_mixer->addSound(std::move(*test));
    if (!playedFirst.empty())
    {
        std::optional<audio::SoundData> first =
            audio::loadSound(files, std::format("{}{}", kSoundFolder, playedFirst));
        if (!first)
        {
            return false;
        }
        m_playedFirst = m_mixer->addSound(std::move(*first));
    }
    m_output = std::make_unique<audio::Output>(*m_mixer, audio::OutputDesc{.silent = silent});
    return true;
}

void GameAudio::update(bool windowHasFocus)
{
    audio::applySettings(*m_mixer, m_settings, windowHasFocus);
    if (m_playedFirst.isValid())
    {
        m_mixer->play(m_playedFirst);
        m_playedFirst = {};
    }
    m_mixer->update();
    m_output->update();
}

void GameAudio::drawPanelSection()
{
    if (!ImGui::CollapsingHeader("Audio"))
    {
        return;
    }
    if (m_output->isSilent())
    {
        ImGui::TextUnformatted("No output: the sounds go nowhere");
        ImGui::SetItemTooltip("There is no device, or --audio off, which is the default with --frames.");
    }
    else
    {
        ImGui::Text("Output: %s", m_output->deviceName().c_str());
        ImGui::Text("%s, %.0f ms late", m_output->backendName().c_str(),
                    static_cast<f64>(m_output->latencySeconds()) * 1000.0);
        ImGui::SetItemTooltip("From the mixer to the device. What the system adds is not in it.");
    }
    const audio::MixerStatistics statistics = m_mixer->statistics();
    ImGui::Text("Voices %u of %u, sounds %u", statistics.voices, audio::Mixer::kMaxVoices, statistics.sounds);
    ImGui::Text("Mixing %.2f%% of a core, at worst %.2f%%", static_cast<f64>(statistics.load) * 100.0,
                static_cast<f64>(statistics.worstLoad) * 100.0);
    ImGui::SetItemTooltip("In the last second. A block that takes more than 100%% is heard as a crackle.");

    for (const audio::Bus bus : audio::kBuses)
    {
        f32& volume = m_settings.volumes[static_cast<usize>(bus)];
        f32 percent = volume * 100.0f;
        if (ImGui::SliderFloat(std::string(toString(bus)).c_str(), &percent, 0.0f, 100.0f, "%.0f%%",
                               ImGuiSliderFlags_AlwaysClamp))
        {
            volume = percent / 100.0f;
        }
    }
    ImGui::Checkbox("Silent in the background", &m_settings.muteInBackground);
    ImGui::SetItemTooltip("While the window does not have the keyboard.");

    // A sound to hear the volumes with.
    const bool playing = m_mixer->isPlaying(m_testVoice);
    if (ImGui::Button("Play the bell"))
    {
        m_mixer->stop(m_testVoice);
        m_testVoice = m_mixer->play(m_testSound, {.bus = m_testBus, .loops = m_testLoops});
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!playing);
    if (ImGui::Button("Stop"))
    {
        m_mixer->stop(m_testVoice);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::Checkbox("Again and again", &m_testLoops);
    if (ImGui::BeginCombo("Bus of the bell", std::string(toString(m_testBus)).c_str()))
    {
        for (const audio::Bus bus : audio::kBuses)
        {
            if (ImGui::Selectable(std::string(toString(bus)).c_str(), bus == m_testBus))
            {
                m_testBus = bus;
            }
        }
        ImGui::EndCombo();
    }
}

} // namespace kay::sandbox
