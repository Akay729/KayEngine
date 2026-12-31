// SPDX-License-Identifier: MIT
#pragma once

// The layers of the engine told to Jolt, which has two kinds of them. Its object layers are the engine's. Its
// broad phase layers are the trees where it looks for the bodies near a place: few, because each is searched
// on its own. What never moves has one that is never rebuilt.

#include "Jolt.h"
#include "kay/physics/CollisionLayer.h"

namespace kay::physics
{

[[nodiscard]] inline JPH::ObjectLayer toJolt(CollisionLayer layer)
{
    return static_cast<JPH::ObjectLayer>(layer);
}

[[nodiscard]] inline CollisionLayer fromJoltLayer(JPH::ObjectLayer layer)
{
    return static_cast<CollisionLayer>(layer);
}

enum class Tree : JPH::BroadPhaseLayer::Type
{
    Static,
    Moving, // Dynamic and Character
    Trigger,
    Query,
};
inline constexpr u32 kTreeCount = 4;

[[nodiscard]] constexpr Tree treeOf(CollisionLayer layer)
{
    switch (layer)
    {
        case CollisionLayer::Static:
            return Tree::Static;
        case CollisionLayer::Dynamic:
        case CollisionLayer::Character:
            return Tree::Moving;
        case CollisionLayer::Trigger:
            return Tree::Trigger;
        case CollisionLayer::Query:
            break;
    }
    return Tree::Query;
}

// Whether `layers` has one of those in `tree`.
[[nodiscard]] constexpr bool anyInTree(LayerMask layers, Tree tree)
{
    for (u32 index = 0; index < kCollisionLayerCount; ++index)
    {
        const auto layer = static_cast<CollisionLayer>(index);
        if (treeOf(layer) == tree && layers.contains(layer))
        {
            return true;
        }
    }
    return false;
}

class TreeOfLayer final : public JPH::BroadPhaseLayerInterface
{
public:
    [[nodiscard]] JPH::uint GetNumBroadPhaseLayers() const override { return kTreeCount; }
    [[nodiscard]] JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override
    {
        return JPH::BroadPhaseLayer(static_cast<JPH::BroadPhaseLayer::Type>(treeOf(fromJoltLayer(layer))));
    }
};

class LayerTouchesTree final : public JPH::ObjectVsBroadPhaseLayerFilter
{
public:
    [[nodiscard]] bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer tree) const override
    {
        for (u32 index = 0; index < kCollisionLayerCount; ++index)
        {
            const auto other = static_cast<CollisionLayer>(index);
            if (treeOf(other) == static_cast<Tree>(tree.GetValue()) && collide(fromJoltLayer(layer), other))
            {
                return true;
            }
        }
        return false;
    }
};

class LayerTouchesLayer final : public JPH::ObjectLayerPairFilter
{
public:
    [[nodiscard]] bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override
    {
        return collide(fromJoltLayer(a), fromJoltLayer(b));
    }
};

// Of a query: the trees worth searching, and the bodies in them.
class MaskTreeFilter final : public JPH::BroadPhaseLayerFilter
{
public:
    explicit MaskTreeFilter(LayerMask layers) : m_layers(layers) {}
    [[nodiscard]] bool ShouldCollide(JPH::BroadPhaseLayer tree) const override
    {
        return anyInTree(m_layers, static_cast<Tree>(tree.GetValue()));
    }

private:
    LayerMask m_layers;
};

class MaskLayerFilter final : public JPH::ObjectLayerFilter
{
public:
    explicit MaskLayerFilter(LayerMask layers) : m_layers(layers) {}
    [[nodiscard]] bool ShouldCollide(JPH::ObjectLayer layer) const override
    {
        return m_layers.contains(fromJoltLayer(layer));
    }

private:
    LayerMask m_layers;
};

} // namespace kay::physics
