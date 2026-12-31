// SPDX-License-Identifier: MIT
// Private to render: FrameLights as shaders/common/lights.slang reads them, for the push constants of the
// passes that light surfaces.
#pragma once

#include "GpuTypes.h"
#include "kay/render/LightingPass.h"

namespace kay::render
{

[[nodiscard]] inline GpuSceneLights gpuSceneLights(const FrameLights& lights)
{
    GpuSceneLights out;
    out.lights = lights.lights;
    out.shadow = lights.shadow;
    out.directionalLights = lights.directionalLights;
    out.lightCount = lights.lightCount;
    out.directionalCount = lights.directionalCount;
    out.shadowLight = lights.shadowLight.value_or(kNoShadow);
    out.ambientLuminance = lights.ambientLuminance;
    out.multipleBounces = lights.multipleBounces ? 1 : 0;
    if (lights.clusters)
    {
        out.clusters = lights.clusters->address;
        out.clusterMaxLights = lights.clusters->maxLights;
    }
    return out;
}

} // namespace kay::render
