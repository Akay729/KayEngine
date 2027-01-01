// SPDX-License-Identifier: MIT
// The descriptions of the settings and of the types of render that files, the console and the editor read by
// the name of their fields (kay/core/Reflection.h).
#pragma once

#include "kay/core/Reflection.h"
#include "kay/render/RenderSettings.h"
#include "kay/render/RenderView.h"

namespace kay::render
{

KAY_DESCRIBED(FrameRateLimit);
KAY_DESCRIBED(GBufferView);
KAY_DESCRIBED(AmbientOcclusionQuality);
KAY_DESCRIBED(AmbientOcclusionSettings);
KAY_DESCRIBED(ShadowFilter);
KAY_DESCRIBED(ShadowSettings);
KAY_DESCRIBED(ExposureMode);
KAY_DESCRIBED(ExposureSettings);
KAY_DESCRIBED(Tonemapper);
KAY_DESCRIBED(AntiAliasing);
KAY_DESCRIBED(MsaaSettings);
KAY_DESCRIBED(LightClusterSettings);
KAY_DESCRIBED(TaaSettings);
KAY_DESCRIBED(RecordingSettings);
// Without RenderSettings::passes, the switches of the passes, whose names the program declares.
KAY_DESCRIBED(RenderSettings);
KAY_DESCRIBED(RenderLight);

} // namespace kay::render
