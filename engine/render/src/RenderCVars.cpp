// SPDX-License-Identifier: MIT
#include "kay/render/RenderCVars.h"

#include <format>
#include <string>
#include <string_view>

#include "kay/core/CVar.h"
#include "kay/core/ReflectionCVars.h"
#include "kay/render/AmbientOcclusionPass.h"
#include "kay/render/Reflection.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/ShadowPass.h"

namespace kay::render
{
namespace
{

void registerPasses(CVarRegistry& registry, RenderSettings& settings)
{
    for (const PassSwitch& pass : settings.passes)
    {
        // Two are a matter of quality; the others, turned off, take the image apart.
        const bool quality = pass.name == AmbientOcclusionPass::kName || pass.name == ShadowPass::kName;
        const std::string name = std::format("r.pass.{}", pass.name);
        const std::string description = std::format("Runs the pass {}", pass.name);
        // By name: the switches move in memory when another pass is declared.
        registry.addBool(
            {name, description, quality ? CVarFlags::Saved : CVarFlags::Development},
            [&settings, passName = pass.name] { return settings.isPassEnabled(passName); },
            [&settings, passName = pass.name](bool enabled) { settings.setPassEnabled(passName, enabled); });
    }
}

} // namespace

void registerCVars(CVarRegistry& registry, RenderSettings& settings)
{
    addVariables(registry, "r", settings);
    registerPasses(registry, settings);
}

} // namespace kay::render
