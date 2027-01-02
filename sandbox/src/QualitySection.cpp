// SPDX-License-Identifier: MIT
#include "QualitySection.h"

#include <format>
#include <string>
#include <utility>

#include <imgui.h>

#include "kay/core/Log.h"
#include "kay/core/Types.h"
#include "kay/io/FileSystem.h"
#include "kay/io/Json.h"
#include "kay/io/Serialize.h"

namespace kay::sandbox
{

QualityRequest drawQualitySection(const game::QualityControl& quality)
{
    QualityRequest request;
    if (!quality.hasPresets() || !ImGui::CollapsingHeader("Quality", ImGuiTreeNodeFlags_DefaultOpen))
    {
        return request;
    }
    const std::optional<render::Quality> current = quality.quality();
    const std::string label =
        current ? std::format("{}{}{}", toString(*current), quality.automatic() ? ", automatic" : "",
                              quality.customized() ? ", changed" : "")
                : std::string("Not chosen yet");
    if (ImGui::BeginCombo("Preset", label.c_str()))
    {
        for (const render::Quality candidate : render::kQualities)
        {
            if (ImGui::Selectable(toString(candidate).data(), candidate == current && !quality.automatic()))
            {
                request.quality = candidate;
            }
        }
        if (ImGui::Selectable("The one for this GPU", quality.automatic()))
        {
            request.automatic = true;
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip(
        "Sets the antialiasing, the ambient occlusion, the shadow and the textures together.\n"
        "What you change afterwards stays.");
    return request;
}

void drawQualityMeasure()
{
    const ImGuiViewport* const viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                                        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;
    if (ImGui::Begin("Quality measure", nullptr, kFlags))
    {
        ImGui::TextUnformatted("Looking for the best quality for this GPU...");
    }
    ImGui::End();
}

bool addToGpuList(const std::filesystem::path& content, const rhi::GpuInfo& gpu,
                  const game::QualityControl& quality, std::string_view scene, platform::Extent2D size)
{
    constexpr std::string_view kList = "sources:/settings/gpus.json";
    io::FileSystem files;
    if (!files.mount("sources", content, io::MountAccess::ReadWrite))
    {
        return false; // already logged why
    }
    render::KnownGpus known;
    if (files.info(kList))
    {
        const std::optional<std::string> text = files.readText(kList);
        const std::optional<io::Json> json = text ? io::Json::parse(*text, kList) : std::nullopt;
        std::optional<render::KnownGpus> list =
            json ? io::fromJson<render::KnownGpus>(*json, kList) : std::nullopt;
        if (!list)
        {
            return false; // the list that is there stays as it is
        }
        known = std::move(*list);
    }
    render::KnownGpu entry;
    entry.name = gpu.name;
    entry.vendorId = gpu.vendorId;
    entry.deviceId = gpu.deviceId;
    entry.quality = quality.quality().value_or(render::Quality::Low);
    entry.driver = gpu.driver;
    entry.scene = scene;
    entry.width = size.width;
    entry.height = size.height;
    entry.milliseconds.assign(quality.milliseconds().begin(), quality.milliseconds().end());
    known.add(std::move(entry));
    const std::optional<std::string> text = io::toJson(known).toText();
    if (!text || !files.writeTextAtomic(kList, *text))
    {
        return false;
    }
    logInfo("\"{}\" is in the list of the GPUs, settings/gpus.json, with {} others", gpu.name,
            known.gpus.size() - 1);
    return true;
}

} // namespace kay::sandbox
