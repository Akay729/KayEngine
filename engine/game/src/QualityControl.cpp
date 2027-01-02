// SPDX-License-Identifier: MIT
#include "kay/game/QualityControl.h"

#include <algorithm>
#include <format>
#include <string_view>
#include <utility>

#include "kay/core/CVar.h"
#include "kay/core/Log.h"
#include "kay/io/FileSystem.h"
#include "kay/io/Json.h"
#include "kay/io/Serialize.h"

namespace kay::game
{
namespace
{

// The document at `path`; nullopt (logged at `failures`) when it cannot be read.
template <typename T>
[[nodiscard]] std::optional<T> readDocument(const io::FileSystem& files, const std::string& path,
                                            LogLevel failures)
{
    const std::optional<std::string> text = files.readText(path);
    if (!text)
    {
        return std::nullopt; // readText has logged why
    }
    const std::optional<io::Json> json = io::Json::parse(*text, path);
    if (!json)
    {
        return std::nullopt; // parse has logged why
    }
    io::JsonReadOptions options;
    options.failures = failures;
    return io::fromJson<T>(*json, path, options);
}

} // namespace

QualityControl::QualityControl(const io::FileSystem& files, CVarRegistry& variables, QualityControlDesc desc)
    : m_files(files), m_variables(variables), m_desc(std::move(desc))
{
}

bool QualityControl::load()
{
    std::optional<render::QualityPresets> presets =
        readDocument<render::QualityPresets>(m_files, m_desc.presets, LogLevel::Error);
    if (!presets)
    {
        return false;
    }
    const std::vector<std::string> problems = render::problemsIn(*presets, m_variables);
    for (const std::string& problem : problems)
    {
        logError("{}: {}", m_desc.presets, problem);
    }
    if (!problems.empty())
    {
        return false;
    }
    m_presets = std::move(*presets);

    if (m_files.info(m_desc.gpus))
    {
        m_gpus = readDocument<render::KnownGpus>(m_files, m_desc.gpus, LogLevel::Warn)
                     .value_or(render::KnownGpus{});
    }
    if (!m_desc.choice.empty() && m_files.info(m_desc.choice))
    {
        m_choice = readDocument<render::QualityChoice>(m_files, m_desc.choice, LogLevel::Warn);
    }
    return true;
}

std::optional<render::Quality> QualityControl::quality() const
{
    return m_choice ? std::optional(m_choice->quality) : std::nullopt;
}

bool QualityControl::customized() const
{
    const render::QualityPreset* const preset = m_choice ? m_presets.find(m_choice->quality) : nullptr;
    return preset != nullptr &&
           std::ranges::any_of(preset->variables,
                               [this](const render::PresetVariable& wanted)
                               {
                                   const CVar* const variable = m_variables.find(wanted.name);
                                   return variable != nullptr &&
                                          variable->textOf(variable->value()) != wanted.value;
                               });
}

void QualityControl::applyPresetOf(render::Quality quality) const
{
    if (const render::QualityPreset* const preset = m_presets.find(quality))
    {
        render::applyPreset(m_variables, *preset, render::PresetApply::Everything);
    }
}

void QualityControl::apply()
{
    if (m_choice)
    {
        applyPresetOf(m_choice->quality);
    }
}

void QualityControl::remember() const
{
    if (m_desc.choice.empty() || !m_choice)
    {
        return;
    }
    const std::optional<std::string> text = io::toJson(*m_choice).toText();
    if (!text || !m_files.writeTextAtomic(m_desc.choice, *text))
    {
        logWarn("The quality of the image is not remembered for the next run");
    }
}

void QualityControl::use(render::Quality quality)
{
    if (!hasPresets())
    {
        return;
    }
    m_meter.reset();
    render::QualityChoice choice;
    choice.quality = quality;
    choice.automatic = false;
    m_choice = std::move(choice);
    apply();
}

void QualityControl::choose(render::Quality quality)
{
    use(quality);
    remember();
}

bool QualityControl::chooseFor(const rhi::GpuInfo& gpu)
{
    if (!hasPresets())
    {
        return true; // there is nothing to choose from
    }
    if (m_choice && m_choice->isFor(gpu))
    {
        logInfo("Quality: {} ({})", toString(m_choice->quality),
                m_choice->automatic ? "chosen for this GPU before" : "chosen by the player");
        return true;
    }
    const render::KnownGpu* const known = m_gpus.find(gpu);
    if (known == nullptr)
    {
        m_choice.reset();
        return false;
    }
    logInfo("Quality: {} (from the list of the GPUs, as \"{}\")", toString(known->quality), known->name);
    m_choice = render::QualityChoice{known->quality, true, gpu.name, gpu.driver};
    remember();
    return true;
}

void QualityControl::forget()
{
    m_choice.reset();
}

void QualityControl::startMeasure(const rhi::GpuInfo& gpu, bool everyPreset)
{
    if (!hasPresets())
    {
        return;
    }
    logInfo("Quality: trying the presets on \"{}\"", gpu.name);
    m_measuredGpu = gpu;
    m_milliseconds.clear();
    m_meter.emplace(render::QualityMeter::kBudgetMilliseconds, everyPreset);
    m_trying = m_meter->trying();
    applyPresetOf(*m_trying);
}

bool QualityControl::addFrame(const rhi::FrameTimings& timings)
{
    if (!m_meter)
    {
        return false;
    }
    if (timings.frameNumber == m_lastFrame)
    {
        return true;
    }
    m_lastFrame = timings.frameNumber;
    // Where the GPU does not time its work, the time between the frames says the same: nothing else limits
    // them during the measure.
    m_meter->addFrame(timings.gpuTimesAvailable ? timings.gpuMilliseconds : timings.intervalMilliseconds);
    const std::optional<render::Quality> trying = m_meter->trying();
    if (trying == m_trying)
    {
        return true;
    }
    logInfo("Quality: {} takes {:.2f} ms", toString(*m_trying), m_meter->milliseconds().back());
    m_trying = trying;
    if (trying)
    {
        applyPresetOf(*trying);
        return true;
    }
    m_milliseconds.assign(m_meter->milliseconds().begin(), m_meter->milliseconds().end());
    m_choice = render::QualityChoice{m_meter->best(), true, m_measuredGpu.name, m_measuredGpu.driver};
    m_meter.reset();
    logInfo("Quality: {} (measured)", toString(m_choice->quality));
    remember();
    apply();
    return false;
}

} // namespace kay::game
