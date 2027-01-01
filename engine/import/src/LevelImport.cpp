// SPDX-License-Identifier: MIT
#include "kay/import/LevelImport.h"

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "Cells.h"
#include "CollisionNodes.h"
#include "kay/assets/CookedAssets.h"
#include "kay/core/Assert.h"

namespace kay::import
{
namespace
{

using assets::kNoIndex;
using scene::LevelNode;

using Matrix = std::array<f32, 16>;

[[nodiscard]] Matrix toColumns(const math::Mat4& matrix)
{
    Matrix values{};
    for (int column = 0; column < 4; ++column)
    {
        for (int row = 0; row < 4; ++row)
        {
            values[static_cast<usize>(4 * column + row)] = matrix[column][row];
        }
    }
    return values;
}

// The parts of the matrices that a file has written in parts.
class WrittenPoses
{
public:
    explicit WrittenPoses(std::span<const math::Pose> poses)
    {
        for (const math::Pose& pose : poses)
        {
            m_poses.emplace(toColumns(pose.matrix()), pose);
        }
    }

    [[nodiscard]] math::Pose find(const Matrix& matrix) const
    {
        const auto written = m_poses.find(matrix);
        return written != m_poses.end() ? written->second
                                        : math::poseFromMatrix(math::matrixFromColumns(matrix));
    }

private:
    std::map<Matrix, math::Pose> m_poses;
};

// A node that gave a shape (extractCells, extractCollision), and has nothing of its own.
[[nodiscard]] bool isOnlyShape(const assets::Node& node)
{
    return node.mesh == kNoIndex && node.light == kNoIndex &&
           (node.name.starts_with(kCellPrefix) || node.name.starts_with(kPortalPrefix) ||
            node.name.ends_with(kCollisionSuffix));
}

// A cell whose sides are those of its box needs only the box.
[[nodiscard]] bool isBox(const assets::Cell& cell)
{
    if (cell.planes.size() != 6)
    {
        return false;
    }
    for (int axis = 0; axis < 3; ++axis)
    {
        math::Vec3 normal(0.0f);
        normal[axis] = 1.0f;
        const auto has = [&cell](const math::Plane& plane)
        {
            return std::ranges::find(cell.planes, plane) != cell.planes.end();
        };
        if (!has({normal, -cell.bounds.min[axis]}) || !has({-normal, cell.bounds.max[axis]}))
        {
            return false;
        }
    }
    return true;
}

void addCells(const assets::SceneAsset& asset, scene::Level& level)
{
    for (const assets::Cell& source : asset.cells)
    {
        scene::LevelCell& cell = level.cells.emplace_back();
        cell.name = source.name;
        cell.min = source.bounds.min;
        cell.max = source.bounds.max;
        if (!isBox(source))
        {
            for (const math::Plane& plane : source.planes)
            {
                cell.planes.emplace_back(plane.normal, plane.offset);
            }
        }
    }
    for (const assets::Portal& source : asset.portals)
    {
        level.portals.push_back({source.name, asset.cells[source.cells[0]].name,
                                 asset.cells[source.cells[1]].name, source.corners});
    }
}

} // namespace

scene::Level levelFromScene(const assets::SceneAsset& asset, std::span<const math::Pose> poses,
                            const scene::LevelModel& model)
{
    scene::Level level;
    level.models.push_back(model);
    const std::vector<Guid> meshes = assets::cookedMeshGuids(model.guid, asset.meshes);
    const WrittenPoses written(poses);

    // A shape with something under it stays. The children come after their parents.
    std::vector<bool> kept(asset.nodes.size());
    for (usize i = asset.nodes.size(); i-- > 0;)
    {
        const assets::Node& node = asset.nodes[i];
        kept[i] = kept[i] || !isOnlyShape(node);
        if (kept[i] && node.parent != kNoIndex)
        {
            kept[node.parent] = true;
        }
    }
    std::vector<u32> ids(asset.nodes.size());
    for (usize i = 0; i < asset.nodes.size(); ++i)
    {
        if (!kept[i])
        {
            continue;
        }
        const assets::Node& source = asset.nodes[i];
        LevelNode& node = level.nodes.emplace_back();
        node.id = static_cast<u32>(level.nodes.size());
        ids[i] = node.id;
        node.parent = source.parent != kNoIndex ? ids[source.parent] : 0;
        node.name = source.name;
        node.setPose(written.find(source.localTransform));
        node.mass = source.mass;
        if (source.mesh != kNoIndex)
        {
            node.mesh = meshes[source.mesh];
        }
        if (source.light != kNoIndex)
        {
            node.light = asset.lights[source.light];
            node.light->name.clear();
        }
    }
    addCells(asset, level);
    return level;
}

void replaceLights(scene::Level& level, const assets::SceneAsset& lights, std::span<const math::Pose> poses)
{
    std::set<u32> parents;
    for (const LevelNode& node : level.nodes)
    {
        parents.insert(node.parent);
    }
    std::erase_if(
        level.nodes, [&parents](const LevelNode& node)
        { return node.light && !node.mesh.isValid() && !node.start && !parents.contains(node.id); });
    for (LevelNode& node : level.nodes)
    {
        node.light.reset();
    }
    const WrittenPoses written(poses);
    for (const assets::Node& source : lights.nodes)
    {
        if (source.light == kNoIndex)
        {
            continue;
        }
        LevelNode node;
        node.id = scene::unusedId(level);
        node.name = source.name;
        node.setPose(written.find(source.worldTransform)); // the same as the local one, in these files
        node.light = lights.lights[source.light];
        node.light->name.clear();
        level.nodes.push_back(std::move(node));
    }
}

} // namespace kay::import
