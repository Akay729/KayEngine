// SPDX-License-Identifier: MIT
#pragma once

#include "kay/math/Math.h"

namespace kay::scene
{

// Component: where an entity is, relative to its parent, or to the scene when it has none.
class Transform
{
public:
    Transform() = default;
    explicit Transform(const math::Mat4& matrix) : m_matrix(matrix) {}

    [[nodiscard]] const math::Mat4& matrix() const { return m_matrix; }
    // The entity and its descendants follow at the next Scene::updateTransforms.
    void set(const math::Mat4& matrix)
    {
        m_matrix = matrix;
        m_changed = true;
    }

private:
    friend class Scene;
    friend class World; // a new parent moves the entity too

    math::Mat4 m_matrix{1.0f};
    bool m_changed = true; // since the last updateTransforms, which has not seen a new one yet
};

} // namespace kay::scene
