// SPDX-License-Identifier: MIT
#pragma once

// The sandbox's window "Scene": it lists the lights of the scene, changes them, adds and removes them, and
// saves them into the scene's lights file (SceneLights.h). It belongs to the sandbox, not to render's
// DebugPanel, because render does not know the scene. Compiled into the tests too (tests/sandbox/).

#include <functional>
#include <string>

#include "kay/core/Types.h"
#include "kay/scene/Scene.h"

namespace kay::sandbox
{

class SceneWindow
{
public:
    static constexpr const char* kWindowName = "Scene";

    // `save` is what "Save lights" does: false, after logging why, when it cannot. Empty when the lights of
    // the scene cannot be saved, and then the button is off.
    explicit SceneWindow(std::function<bool(const scene::Scene&)> save);

    // Draws the window, within a frame of ImGui. Its controls change the lights of `scene` and the transforms
    // of their entities: call it before Scene::updateTransforms, so that the changes are in the frame being
    // drawn. A new light takes the position and the direction of the scene's camera. "Delete" takes the
    // entity away with the light, but for one that has a mesh too, as the lamp of a level can.
    void draw(scene::Scene& scene);

private:
    enum class SaveState : u8
    {
        Untouched, // nothing has changed since the scene was opened
        Changed,   // something has, and it is not in the file
        Saved,
        Failed,
    };

    void drawList(scene::Scene& scene);
    void drawSelectedLight(scene::Scene& scene);
    void drawSaving(scene::Scene& scene);
    // How many entities there are, and how many have each component.
    void drawWorld(const scene::World& world);

    std::function<bool(const scene::Scene&)> m_save;
    scene::Entity m_selected; // stale once its light is destroyed
    SaveState m_saveState = SaveState::Untouched;
    std::string m_text; // working memory for the lines of the window
};

} // namespace kay::sandbox
