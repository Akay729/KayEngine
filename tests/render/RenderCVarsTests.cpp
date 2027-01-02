// SPDX-License-Identifier: MIT
// The settings of the renderer as variables with a name (kay::render::registerCVars): the variable and the
// field are the same value, whoever changes it. Without a GPU.
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "ScratchDirectory.h"
#include "kay/core/CVar.h"
#include "kay/core/Types.h"
#include "kay/io/FileSystem.h"
#include "kay/io/SettingsFile.h"
#include "kay/render/RenderCVars.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/Renderer.h"

namespace
{

using kay::CVar;
using kay::CVarFlags;
using kay::CVarRegistry;
using kay::CVarType;
using kay::CVarValue;
using kay::f32;
using kay::i64;
using kay::u32;
using kay::render::RenderSettings;

// The settings of a program with the passes of the Renderer, and their variables.
struct Program
{
    Program()
    {
        kay::render::Renderer::declarePasses(settings);
        kay::render::registerCVars(registry, settings);
    }

    // The value of a variable as text; "?" for an unknown name.
    [[nodiscard]] std::string text(std::string_view name) const
    {
        const CVar* const variable = registry.find(name);
        return variable == nullptr ? "?" : variable->textOf(variable->value());
    }

    RenderSettings settings;
    CVarRegistry registry;
};

// Another value the variable accepts.
[[nodiscard]] CVarValue otherValue(const CVar& variable)
{
    const CVarValue value = variable.value();
    if (const bool* const boolean = std::get_if<bool>(&value))
    {
        return !*boolean;
    }
    if (variable.type() == CVarType::Int || variable.type() == CVarType::Real)
    {
        return value == variable.maximum() ? variable.minimum() : variable.maximum();
    }
    return value == CVarValue(variable.enumNames().front()) ? variable.enumNames().back()
                                                            : variable.enumNames().front();
}

} // namespace

TEST_CASE("render::registerCVars: changing the variables changes the settings")
{
    Program program;
    RenderSettings& settings = program.settings;
    for (const std::string_view line : {"r.vsync off",
                                        "r.lowLatency off",
                                        "r.frameRateLimit custom",
                                        "r.customFrameRate 72",
                                        "r.resolutionScale 0.5",
                                        "r.anisotropy 4",
                                        "r.textureMaxSize 512",
                                        "r.textureStreaming off",
                                        "r.textureBudgetMiB 300",
                                        "r.uploadMiBPerFrame 32",
                                        "r.frustumCulling off",
                                        "r.freezeCulling on",
                                        "r.levelsOfDetail off",
                                        "r.maxDetailError 4",
                                        "r.gbufferView map-occlusion",
                                        "r.depthViewRange 50",
                                        "r.antiAliasing msaa",
                                        "r.taa.sharpness 0.75",
                                        "r.msaa.samples 8",
                                        "r.msaa.everySample on",
                                        "r.jitter on",
                                        "r.ambientLuminance 12.5",
                                        "r.emissiveScale 100",
                                        "r.lightmaps off",
                                        "r.lightProbes off",
                                        "r.reflectionProbes off",
                                        "r.clusterMaxLights 128",
                                        "r.ambientOcclusion.quality ultra",
                                        "r.ambientOcclusion.halfResolution off",
                                        "r.ambientOcclusion.multipleBounces off",
                                        "r.ambientOcclusion.radius 1.5",
                                        "r.ambientOcclusion.intensity 2",
                                        "r.shadow.resolution 1024",
                                        "r.shadow.filter single",
                                        "r.shadow.depthBias 100",
                                        "r.shadow.slopeBias 3",
                                        "r.shadow.normalOffset 4",
                                        "r.exposure.mode manual",
                                        "r.exposure.ev100 9.5",
                                        "r.exposure.compensation -1",
                                        "r.exposure.minEv100 2",
                                        "r.exposure.maxEv100 14",
                                        "r.exposure.lowPercentile 0.2",
                                        "r.exposure.highPercentile 0.8",
                                        "r.exposure.speedToLight 5",
                                        "r.exposure.speedToDark 6",
                                        "r.tonemapper aces",
                                        "r.dithering off",
                                        "r.pass.GBuffer off",
                                        "r.pass.Shadow off",
                                        "r.pass.AmbientOcclusion off",
                                        "r.pass.LightClusters off",
                                        "r.pass.Lighting off",
                                        "r.pass.Transparent off",
                                        "r.pass.DebugDraw off"})
    {
        CAPTURE(line);
        CHECK(program.registry.execute(line).succeeded);
    }
    CHECK_FALSE(settings.vsync);
    CHECK_FALSE(settings.lowLatency);
    CHECK((settings.frameRateLimit == kay::render::FrameRateLimit::Custom));
    CHECK(settings.customFrameRate == 72u);
    CHECK(settings.resolutionScale == 0.5f);
    CHECK(settings.anisotropy == 4u);
    CHECK(settings.textureMaxSize == 512u);
    CHECK_FALSE(settings.textureStreaming);
    CHECK(settings.textureBudgetMiB == 300u);
    CHECK(settings.uploadMiBPerFrame == 32u);
    CHECK_FALSE(settings.frustumCulling);
    CHECK_FALSE(settings.levelsOfDetail);
    CHECK(settings.maxDetailError == 4.0f);
    CHECK(settings.freezeCulling);
    CHECK((settings.gbufferView == kay::render::GBufferView::MapOcclusion));
    CHECK(settings.depthViewRange == 50.0f);
    CHECK((settings.antiAliasing == kay::render::AntiAliasing::Msaa));
    CHECK(settings.taa.sharpness == 0.75f);
    CHECK(settings.msaa.samples == 8u);
    CHECK(settings.msaa.everySample);
    CHECK(settings.jitter);
    CHECK(settings.ambientLuminance == 12.5f);
    CHECK(settings.emissiveScale == 100.0f);
    CHECK_FALSE(settings.lightmaps);
    CHECK_FALSE(settings.lightProbes);
    CHECK_FALSE(settings.reflectionProbes);
    CHECK(settings.lightClusters.maxLights == 128u);
    CHECK((settings.ambientOcclusion.quality == kay::render::AmbientOcclusionQuality::Ultra));
    CHECK_FALSE(settings.ambientOcclusion.halfResolution);
    CHECK_FALSE(settings.ambientOcclusion.multipleBounces);
    CHECK(settings.ambientOcclusion.radius == 1.5f);
    CHECK(settings.ambientOcclusion.intensity == 2.0f);
    CHECK(settings.shadow.resolution == 1024u);
    CHECK((settings.shadow.filter == kay::render::ShadowFilter::Single));
    CHECK(settings.shadow.depthBias == 100.0f);
    CHECK(settings.shadow.slopeBias == 3.0f);
    CHECK(settings.shadow.normalOffset == 4.0f);
    CHECK((settings.exposure.mode == kay::render::ExposureMode::Manual));
    CHECK(settings.exposure.ev100 == 9.5f);
    CHECK(settings.exposure.compensation == -1.0f);
    CHECK(settings.exposure.minEv100 == 2.0f);
    CHECK(settings.exposure.maxEv100 == 14.0f);
    CHECK(settings.exposure.lowPercentile == 0.2f);
    CHECK(settings.exposure.highPercentile == 0.8f);
    CHECK(settings.exposure.speedToLight == 5.0f);
    CHECK(settings.exposure.speedToDark == 6.0f);
    CHECK((settings.tonemapper == kay::render::Tonemapper::Aces));
    CHECK_FALSE(settings.dithering);
    REQUIRE(settings.passes.size() == 7u);
    CHECK(std::ranges::none_of(settings.passes, &kay::render::PassSwitch::enabled));
    // The lines above name every variable there is.
    CHECK(program.registry.variables().size() == 63u);
}

TEST_CASE("render::registerCVars: changing the settings changes the variables")
{
    Program program;
    RenderSettings& settings = program.settings;
    CHECK(program.text("r.vsync") == "on");
    CHECK(program.text("r.resolutionScale") == "1");
    CHECK(program.text("r.antiAliasing") == "taa");
    CHECK(program.text("r.exposure.mode") == "automatic");
    CHECK(program.text("r.pass.Shadow") == "on");

    settings.vsync = false;
    settings.resolutionScale = 0.67f;
    settings.antiAliasing = kay::render::AntiAliasing::None;
    settings.exposure.mode = kay::render::ExposureMode::Camera;
    settings.tonemapper = kay::render::Tonemapper::PbrNeutral;
    settings.gbufferView = kay::render::GBufferView::MsaaEdges;
    settings.setPassEnabled("Shadow", false);
    CHECK(program.text("r.vsync") == "off");
    CHECK(program.text("r.resolutionScale") == "0.67");
    CHECK(program.text("r.antiAliasing") == "none");
    CHECK(program.text("r.exposure.mode") == "camera");
    CHECK(program.text("r.tonemapper") == "pbr-neutral");
    CHECK(program.text("r.gbufferView") == "msaa-edges");
    CHECK(program.text("r.pass.Shadow") == "off");

    // The numbers that can only be some: one in between shows as the nearest, the one the renderer uses.
    settings.shadow.resolution = 1000;
    settings.msaa.samples = 5;
    settings.anisotropy = 64;
    CHECK(program.text("r.shadow.resolution") == "1024");
    CHECK(program.text("r.msaa.samples") == "4");
    CHECK(program.text("r.anisotropy") == "16");

    // The switches are found by name: another pass, which may move them in memory, changes nothing.
    for (const std::string_view name : {"One", "Two", "Three", "Four", "Five", "Six"})
    {
        settings.declarePass(name);
    }
    CHECK(program.registry.execute("r.pass.Shadow on").succeeded);
    CHECK(settings.isPassEnabled("Shadow"));
}

TEST_CASE("render::registerCVars: every variable changes, alone, and goes back to its default")
{
    Program program;
    CVarRegistry& registry = program.registry;
    std::vector<std::string> before;
    for (const CVar& variable : registry.variables())
    {
        before.push_back(variable.textOf(variable.value()));
    }
    for (const CVar& changed : registry.variables())
    {
        CAPTURE(changed.name());
        CHECK_FALSE(changed.description().empty());
        CHECK_FALSE(changed.description().ends_with('.'));
        const CVarValue value = otherValue(changed);
        REQUIRE((value != changed.value()));
        CHECK(registry.setValue(changed.name(), value).succeeded);
        CHECK((changed.value() == value));
        for (kay::usize i = 0; i < before.size(); ++i)
        {
            const CVar& variable = registry.variables()[i];
            CHECK((variable.textOf(variable.value()) == before[i]) == (&variable != &changed));
        }
        CHECK(registry.setValue(changed.name(), changed.defaultValue()).succeeded);
        CHECK((changed.value() == changed.defaultValue()));
    }
}

TEST_CASE("render::registerCVars: the values stay in the ranges of the settings")
{
    Program program;
    const RenderSettings& settings = program.settings;
    CHECK(program.registry.execute("r.resolutionScale 0").succeeded);
    CHECK(settings.resolutionScale == RenderSettings::kMinResolutionScale);
    CHECK(program.registry.execute("r.customFrameRate 5000").succeeded);
    CHECK(settings.customFrameRate == RenderSettings::kMaxFrameRate);
    CHECK(program.registry.execute("r.exposure.ev100 100").succeeded);
    CHECK(settings.exposure.ev100 == kay::render::ExposureSettings::kMaxEv100);
    // A number that is not among the choices is refused.
    CHECK_FALSE(program.registry.execute("r.shadow.resolution 1000").succeeded);
    CHECK(settings.shadow.resolution == RenderSettings{}.shadow.resolution);
}

TEST_CASE("render::registerCVars: what is saved is the player's choice, not the debugging or the scene")
{
    const Program program;
    const auto flags = [&program](std::string_view name)
    {
        const CVar* const variable = program.registry.find(name);
        REQUIRE(variable != nullptr);
        return variable->flags();
    };
    for (const std::string_view name : {"r.vsync", "r.frameRateLimit", "r.resolutionScale", "r.antiAliasing",
                                        "r.fxaa.quality", "r.smaa.quality", "r.dynamicResolution.enabled",
                                        "r.dynamicResolution.minScale", "r.dynamicResolution.targetFrameRate",
                                        "r.exposure.mode", "r.pass.AmbientOcclusion", "r.pass.Shadow"})
    {
        CAPTURE(name);
        CHECK((flags(name) == CVarFlags::Saved));
    }
    for (const std::string_view name :
         {"r.gbufferView", "r.freezeCulling", "r.jitter", "r.dynamicResolution.forcedScale",
          "r.clusterMaxLights", "r.pass.GBuffer", "r.pass.LightClusters", "r.pass.Lighting"})
    {
        CAPTURE(name);
        CHECK((flags(name) == CVarFlags::Development));
    }
    CHECK((flags("r.ambientLuminance") == CVarFlags::None));
    CHECK((flags("r.emissiveScale") == CVarFlags::None));
    CHECK((flags("r.lightmaps") == CVarFlags::None));
    CHECK((flags("r.lightProbes") == CVarFlags::None));

    // For the players the debugging is not there.
    RenderSettings settings;
    kay::render::Renderer::declarePasses(settings);
    CVarRegistry registry(false);
    kay::render::registerCVars(registry, settings);
    CHECK(registry.find("r.gbufferView") == nullptr);
    CHECK(registry.find("r.pass.Lighting") == nullptr);
    CHECK(registry.find("r.pass.Shadow") != nullptr);
}

TEST_CASE("render::registerCVars: every setting to remember goes through the file of the settings")
{
    const kay::tests::ScratchDirectory scratch;
    kay::io::FileSystem files;
    REQUIRE(files.mount("user", scratch.path(), kay::io::MountAccess::ReadWrite));
    Program before;
    kay::io::SettingsFile file(files, before.registry, {"user:/settings.json", 1, {}});
    kay::usize saved = 0;
    for (const CVar& variable : before.registry.variables())
    {
        if (kay::hasFlag(variable.flags(), CVarFlags::Saved))
        {
            const std::string name = variable.name();
            CAPTURE(name);
            CHECK(before.registry.setValue(name, otherValue(variable)).succeeded);
            ++saved;
        }
    }
    CHECK(saved > 20u);
    REQUIRE(file.save());

    Program after;
    kay::io::SettingsFile(files, after.registry, {"user:/settings.json", 1, {}}).load();
    for (const CVar& variable : before.registry.variables())
    {
        CAPTURE(variable.name());
        CHECK(after.text(variable.name()) == before.text(variable.name()));
    }
}
