// SPDX-License-Identifier: MIT
#include "GameAudio.h"

#include <algorithm>
#include <cmath>
#include <string>

#include <imgui.h>

#include "kay/audio/Bus.h"
#include "kay/core/Log.h"
#include "kay/game/SoundEmitter.h"

namespace kay::sandbox
{
namespace
{

constexpr std::string_view kSoundBank = "content:/sounds/sandbox.sounds.json";
// The quietest that the bars of the buses show, in dB.
constexpr f32 kQuietestLevel = -60.0f;

// A peak from 0 to 1 as a part of a bar, in dB as the ear hears it.
[[nodiscard]] f32 levelFraction(f32 peak)
{
    const f32 decibels = 20.0f * std::log10(std::max(peak, 1e-6f));
    return std::clamp(1.0f - decibels / kQuietestLevel, 0.0f, 1.0f);
}

} // namespace

void GameAudio::registerCVars(CVarRegistry& registry)
{
    audio::registerCVars(registry, m_settings);
}

bool GameAudio::start(const io::FileSystem& files, JobSystem* jobs, bool silent, std::string_view playedFirst)
{
    m_mixer = audio::Mixer::create(jobs);
    if (!m_mixer)
    {
        return false; // already logged why
    }
    m_player.emplace(*m_mixer);
    if (!m_player->load(files, kSoundBank))
    {
        return false; // already logged why
    }
    if (!playedFirst.empty())
    {
        m_playedFirst = m_player->find(playedFirst);
        if (!m_playedFirst)
        {
            logError("There is no sound event '{}' in {}", playedFirst, kSoundBank);
            return false;
        }
    }
    m_contacts.emplace(*m_player);
    m_output = std::make_unique<audio::Output>(*m_mixer, audio::OutputDesc{.silent = silent});
    return true;
}

void GameAudio::update(scene::World& world, const scene::Camera& camera, bool windowHasFocus)
{
    m_listener = camera.position;
    audio::applySettings(*m_mixer, m_settings, windowHasFocus);
    if (m_playedFirst)
    {
        m_player->play(*m_playedFirst, {.position = m_listener});
        m_playedFirst.reset();
    }
    game::updateSounds(world, *m_player, camera);
    m_player->update();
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
    ImGui::Text("Mixing %.2f%% of a core, at worst %.2f%%", static_cast<f64>(statistics.load) * 100.0,
                static_cast<f64>(statistics.worstLoad) * 100.0);
    ImGui::SetItemTooltip("In the last second. A block that takes more than 100%% is heard as a crackle.");
    const u32 real = m_player->realCount();
    ImGui::Text("Voices %u of %u, and %u virtual", real, audio::SoundPlayer::kMaxRealVoices,
                m_player->instanceCount() - std::min(real, m_player->instanceCount()));
    ImGui::SetItemTooltip("The virtual ones cannot be heard, and are not mixed: too far, in a silent bus, or "
                          "left out by others that matter more.");
    if (statistics.lateFrames > 0)
    {
        ImGui::Text("Late music: %.2f s",
                    static_cast<f64>(statistics.lateFrames) / static_cast<f64>(audio::kSampleRate));
        ImGui::SetItemTooltip(
            "The silence where a piece of a streamed sound was not ready, since the start.");
    }
    drawBuses();
    ImGui::Checkbox("Silent in the background", &m_settings.muteInBackground);
    ImGui::SetItemTooltip("While the window does not have the keyboard.");
    drawEvents();
    drawInstances();
}

void GameAudio::drawBuses()
{
    for (const audio::Bus bus : audio::kBuses)
    {
        const std::string name(toString(bus));
        ImGui::PushID(name.c_str());
        // How loud it is now, over the volume that the user chooses.
        ImGui::ProgressBar(levelFraction(m_mixer->busLevel(bus)), {ImGui::CalcItemWidth(), 4.0f}, "");
        f32& volume = m_settings.volumes[static_cast<usize>(bus)];
        f32 percent = volume * 100.0f;
        if (ImGui::SliderFloat(name.c_str(), &percent, 0.0f, 100.0f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp))
        {
            volume = percent / 100.0f;
        }
        ImGui::PopID();
    }
}

void GameAudio::drawEvents()
{
    for (u32 i = 0; i < m_player->eventCount(); ++i)
    {
        const audio::SoundEventId id{i};
        const audio::SoundEventDesc& event = m_player->event(id);
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::Button("Play"))
        {
            m_player->play(id, {.position = m_listener});
        }
        ImGui::SameLine();
        ImGui::Text(event.streams ? "%s, streamed" : "%s", event.name.c_str());
        if (event.distance)
        {
            ImGui::SetItemTooltip("Bus %s, priority %u. It stays where the camera is now, and is heard up to "
                                  "%.0f m from there.",
                                  std::string(toString(event.bus)).c_str(), event.priority,
                                  static_cast<f64>(event.distance->farthest));
        }
        else
        {
            ImGui::SetItemTooltip("Bus %s, priority %u. As loud everywhere.",
                                  std::string(toString(event.bus)).c_str(), event.priority);
        }
        ImGui::PopID();
    }
}

void GameAudio::drawInstances()
{
    m_player->describe(m_instances);
    if (m_instances.empty() ||
        !ImGui::BeginTable("Playing", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
    {
        return;
    }
    ImGui::TableSetupColumn("Playing");
    ImGui::TableSetupColumn("Sound");
    ImGui::TableSetupColumn("Loudness");
    ImGui::TableSetupColumn("");
    ImGui::TableHeadersRow();
    for (const audio::SoundInstanceInfo& instance : m_instances)
    {
        ImGui::PushID(static_cast<int>(instance.id.serial));
        ImGui::TableNextRow();
        ImGui::BeginDisabled(instance.isVirtual);
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(m_player->event(instance.event).name.c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%u", instance.sound + 1);
        ImGui::TableNextColumn();
        ImGui::Text(instance.isVirtual ? "%.3f, virtual" : "%.3f", static_cast<f64>(instance.loudness));
        ImGui::EndDisabled();
        ImGui::TableNextColumn();
        if (ImGui::SmallButton("Stop"))
        {
            m_player->stop(instance.id);
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
}

} // namespace kay::sandbox
