// SPDX-License-Identifier: MIT
#include "kay/render/QualityPresets.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <format>
#include <utility>

#include "kay/core/CVar.h"
#include "kay/core/Log.h"
#include "kay/rhi/Device.h"

namespace kay::render
{
namespace
{

// True when `part` is in `text`, whatever the case of its letters.
[[nodiscard]] bool contains(std::string_view text, std::string_view part)
{
    const auto same = [](char a, char b)
    {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    };
    return !std::ranges::search(text, part, same).empty();
}

[[nodiscard]] std::vector<std::string> namesOf(const QualityPreset& preset)
{
    std::vector<std::string> names;
    names.reserve(preset.variables.size());
    for (const PresetVariable& variable : preset.variables)
    {
        names.push_back(variable.name);
    }
    std::ranges::sort(names);
    return names;
}

} // namespace

KAY_REFLECT_ENUM(Quality, "render.Quality", KAY_ENUM_VALUE(Low, "low"), KAY_ENUM_VALUE(Medium, "medium"),
                 KAY_ENUM_VALUE(High, "high"), KAY_ENUM_VALUE(Ultra, "ultra"))
KAY_REFLECT(PresetVariable, "render.PresetVariable", 1, KAY_FIELD(name), KAY_FIELD(value))
KAY_REFLECT(QualityPreset, "render.QualityPreset", 1, KAY_FIELD(quality), KAY_FIELD(variables))
KAY_REFLECT(QualityPresets, "render.QualityPresets", 1, KAY_FIELD(presets))
KAY_REFLECT(KnownGpu, "render.KnownGpu", 1, KAY_FIELD(name), KAY_FIELD(vendorId), KAY_FIELD(deviceId),
            KAY_FIELD(quality), KAY_FIELD(driver), KAY_FIELD(scene), KAY_FIELD(width), KAY_FIELD(height),
            KAY_FIELD(milliseconds))
KAY_REFLECT(KnownGpus, "render.KnownGpus", 1, KAY_FIELD(gpus))
KAY_REFLECT(QualityChoice, "render.QualityChoice", 1, KAY_FIELD(quality), KAY_FIELD(automatic),
            KAY_FIELD(gpu), KAY_FIELD(driver))

std::string_view toString(Quality quality)
{
    switch (quality)
    {
        case Quality::Low:
            return "Low";
        case Quality::Medium:
            return "Medium";
        case Quality::High:
            return "High";
        case Quality::Ultra:
            return "Ultra";
    }
    return "Unknown";
}

const QualityPreset* QualityPresets::find(Quality quality) const
{
    const auto found = std::ranges::find(presets, quality, &QualityPreset::quality);
    return found != presets.end() ? &*found : nullptr;
}

std::vector<std::string> problemsIn(const QualityPresets& presets, CVarRegistry& variables)
{
    std::vector<std::string> problems;
    for (const Quality quality : kQualities)
    {
        const auto count = std::ranges::count(presets.presets, quality, &QualityPreset::quality);
        if (count != 1)
        {
            problems.push_back(std::format("{} presets for the quality {}", count, toString(quality)));
        }
    }
    for (const QualityPreset& preset : presets.presets)
    {
        if (namesOf(preset) != namesOf(presets.presets.front()))
        {
            problems.push_back(std::format("{} does not have the same variables as {}",
                                           toString(preset.quality),
                                           toString(presets.presets.front().quality)));
        }
        for (const PresetVariable& wanted : preset.variables)
        {
            const CVar* const variable = variables.find(wanted.name);
            if (variable == nullptr)
            {
                problems.push_back(
                    std::format("{}: there is no variable {}", toString(preset.quality), wanted.name));
                continue;
            }
            if (!hasFlag(variable->flags(), CVarFlags::Saved))
            {
                problems.push_back(std::format("{}: {} is not a setting of the player",
                                               toString(preset.quality), wanted.name));
            }
            const CVarValue before = variable->value();
            const CVarReply reply = variables.setFromText(wanted.name, wanted.value);
            if (!reply.succeeded)
            {
                problems.push_back(std::format("{}: {}", toString(preset.quality), reply.text));
            }
            else if (const std::string taken = variable->textOf(variable->value()); taken != wanted.value)
            {
                // Out of the range, or written in another way: what is in the file must be what is used.
                problems.push_back(std::format("{}: {} is {}, which becomes {}", toString(preset.quality),
                                               wanted.name, wanted.value, taken));
            }
            static_cast<void>(variables.setValue(wanted.name, before));
        }
    }
    return problems;
}

void applyPreset(CVarRegistry& variables, const QualityPreset& preset, PresetApply apply)
{
    for (const PresetVariable& wanted : preset.variables)
    {
        CVarReply reply = variables.setDefault(wanted.name, wanted.value);
        if (reply.succeeded && apply == PresetApply::Everything)
        {
            reply = variables.setFromText(wanted.name, wanted.value);
        }
        if (!reply.succeeded)
        {
            logWarn("Preset {}: {}", toString(preset.quality), reply.text);
        }
    }
}

const KnownGpu* KnownGpus::find(const rhi::GpuInfo& gpu) const
{
    for (const KnownGpu& known : gpus)
    {
        if (known.vendorId != 0 && known.vendorId == gpu.vendorId && known.deviceId == gpu.deviceId)
        {
            return &known;
        }
    }
    for (const KnownGpu& known : gpus)
    {
        if (known.vendorId == 0 && !known.name.empty() && contains(gpu.name, known.name))
        {
            return &known;
        }
    }
    return nullptr;
}

void KnownGpus::add(KnownGpu gpu)
{
    const auto same = [&gpu](const KnownGpu& known)
    {
        return gpu.vendorId != 0 && known.vendorId != 0
                   ? known.vendorId == gpu.vendorId && known.deviceId == gpu.deviceId
                   : !known.name.empty() && contains(gpu.name, known.name);
    };
    const auto found = std::ranges::find_if(gpus, same);
    if (found != gpus.end())
    {
        *found = std::move(gpu);
    }
    else
    {
        gpus.push_back(std::move(gpu));
    }
}

bool QualityChoice::isFor(const rhi::GpuInfo& info) const
{
    return !automatic || (gpu == info.name && driver == info.driver);
}

QualityMeter::QualityMeter(f32 budgetMilliseconds, bool everyPreset)
    : m_budget(budgetMilliseconds), m_everyPreset(everyPreset)
{
    m_milliseconds.reserve(kQualities.size());
    m_frames.reserve(kFrames);
}

std::optional<Quality> QualityMeter::trying() const
{
    const usize next = m_milliseconds.size();
    if (next == kQualities.size() || (!m_stillWithin && !m_everyPreset))
    {
        return std::nullopt;
    }
    return kQualities[next];
}

void QualityMeter::addFrame(f64 milliseconds)
{
    const std::optional<Quality> quality = trying();
    if (!quality)
    {
        return;
    }
    ++m_frameCount;
    m_spent += milliseconds;
    if (m_warm)
    {
        m_frames.push_back(static_cast<f32>(milliseconds));
    }
    const bool tooSlow = m_spent >= kMaxMilliseconds && m_frameCount >= kMinFrames;
    if (m_frameCount < (m_warm ? kFrames : kWarmUpFrames) && !tooSlow)
    {
        return;
    }
    m_frameCount = 0;
    m_spent = 0.0;
    m_warm = !m_warm;
    if (m_warm)
    {
        return; // the warm-up is over
    }
    const auto middle = m_frames.begin() + static_cast<std::ptrdiff_t>(m_frames.size() / 2);
    std::ranges::nth_element(m_frames, middle);
    const f32 median = *middle;
    m_milliseconds.push_back(median);
    m_frames.clear();
    m_stillWithin = m_stillWithin && median <= m_budget;
    if (m_stillWithin)
    {
        m_best = *quality;
    }
}

} // namespace kay::render
