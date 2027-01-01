// SPDX-License-Identifier: MIT
#pragma once

#include "kay/core/Types.h"

namespace kay::render
{
struct RenderSettings;
} // namespace kay::render

namespace kay::editor
{

enum class BakeQuality : u8;
class LevelBake;

// The window that computes the lightmaps of the level, shows how it goes, and how they look.
class BakePanel
{
public:
    static constexpr const char* kWindowName = "Lightmaps";

    enum class Action : u8
    {
        None,
        Bake,
        Cancel,
    };
    struct Status
    {
        const LevelBake* bake = nullptr;
        // Why they cannot be computed: nullptr when they can.
        const char* obstacle = nullptr;
        bool isModified = false; // the level: it is saved first
        u32 objects = 0;         // that have a lightmap in the 3D view
        u32 pages = 0;
    };

    // What the user wants. `quality` and what the 3D view shows change here.
    [[nodiscard]] static Action draw(const Status& status, BakeQuality& quality,
                                     render::RenderSettings& settings);
};

} // namespace kay::editor
