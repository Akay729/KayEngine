// SPDX-License-Identifier: MIT
#pragma once

namespace kay
{
class CVarRegistry;
}

namespace kay::render
{

struct RenderSettings;

// Gives every field of `settings` a name in `registry`: "r." and the name of the field, such as
// r.resolutionScale, r.taa.sharpness or r.exposure.mode; the passes that can be turned off are
// r.pass.GBuffer, r.pass.Shadow and so on. The variables read and write `settings` itself, as the debug panel
// does, so `settings` stays where it is, and alive, as long as the registry has them.
//
// Call it after Renderer::declarePasses, since the passes declared later get no variable, and before applying
// what the user has chosen: the values at this moment are the defaults. The flag Saved is on what a player
// chooses once for their machine or their taste; Development on what only helps to inspect the frame. The
// ambient light and the scale of the emissive colors have neither: they belong to the scene.
void registerCVars(CVarRegistry& registry, RenderSettings& settings);

} // namespace kay::render
