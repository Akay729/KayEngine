// SPDX-License-Identifier: MIT
#pragma once

// A small glTF file for the tests of what import reads from the names of the nodes: cells, portals and the
// shapes for the collisions.

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <format>
#include <iterator>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "ScratchDirectory.h"
#include "kay/core/File.h"
#include "kay/core/Types.h"
#include "kay/math/Bounds.h"
#include "kay/math/Math.h"

namespace kay::tests
{

// A node of a test file, with a mesh of its own unless it has no triangles.
struct TestNode
{
    std::string name;
    std::vector<math::Vec3> positions;
    std::vector<u32> indices;
    math::Vec3 translation{0.0f};
    math::Vec3 scale{1.0f};
};

// A solid between two polygons with the same number of corners: `bottom` and the same, moved by `up`.
[[nodiscard]] inline TestNode prism(std::string name, const std::vector<math::Vec3>& bottom,
                                    const math::Vec3& up)
{
    TestNode node;
    node.name = std::move(name);
    node.positions = bottom;
    const auto count = static_cast<u32>(bottom.size());
    std::ranges::transform(bottom, std::back_inserter(node.positions),
                           [&up](const math::Vec3& corner) { return corner + up; });
    for (u32 i = 0; i < count; ++i)
    {
        const u32 next = (i + 1) % count;
        for (const u32 index : {i, next, next + count, i, next + count, i + count})
        {
            node.indices.push_back(index);
        }
        if (i >= 2)
        {
            for (const u32 index : {0u, i - 1, i, count, count + i, count + i - 1})
            {
                node.indices.push_back(index);
            }
        }
    }
    return node;
}

[[nodiscard]] inline TestNode box(std::string name, const math::Vec3& min, const math::Vec3& max)
{
    return prism(std::move(name),
                 {{min.x, min.y, min.z}, {max.x, min.y, min.z}, {max.x, min.y, max.z}, {min.x, min.y, max.z}},
                 math::Vec3(0.0f, max.y - min.y, 0.0f));
}

// A polygon as a fan of triangles around its first corner.
[[nodiscard]] inline TestNode polygon(std::string name, std::vector<math::Vec3> corners)
{
    TestNode node;
    node.name = std::move(name);
    node.positions = std::move(corners);
    for (u32 i = 2; i < node.positions.size(); ++i)
    {
        node.indices.insert(node.indices.end(), {0, i - 1, i});
    }
    return node;
}

// Writes `nodes` as level.gltf, with its buffer beside it, and gives its path.
[[nodiscard]] inline std::filesystem::path writeLevel(const ScratchDirectory& folder,
                                                      std::span<const TestNode> nodes)
{
    std::vector<std::byte> buffer;
    const auto append = [&buffer](const auto& values)
    {
        const auto bytes = std::as_bytes(std::span(values));
        buffer.insert(buffer.end(), bytes.begin(), bytes.end());
        return bytes.size();
    };
    std::string nodeList;
    std::string roots;
    std::string meshes;
    std::string accessors;
    std::string views;
    u32 meshCount = 0;
    for (usize i = 0; i < nodes.size(); ++i)
    {
        const TestNode& node = nodes[i];
        const char* const comma = i == 0 ? "" : ",";
        roots += std::format("{}{}", comma, i);
        nodeList += std::format(R"({}{{"name":"{}","translation":[{},{},{}],"scale":[{},{},{}])", comma,
                                node.name, node.translation.x, node.translation.y, node.translation.z,
                                node.scale.x, node.scale.y, node.scale.z);
        if (!node.indices.empty())
        {
            math::Aabb bounds;
            for (const math::Vec3& position : node.positions)
            {
                bounds.expand(position);
            }
            const char* const meshComma = meshCount == 0 ? "" : ",";
            nodeList += std::format(R"(,"mesh":{})", meshCount);
            meshes += std::format(
                R"({}{{"name":"{}","primitives":[{{"attributes":{{"POSITION":{}}},"indices":{}}}]}})",
                meshComma, node.name, meshCount * 2, meshCount * 2 + 1);
            accessors += std::format(R"({}{{"bufferView":{},"componentType":5126,"count":{},"type":"VEC3",)"
                                     R"("min":[{},{},{}],"max":[{},{},{}]}},)"
                                     R"({{"bufferView":{},"componentType":5125,"count":{},"type":"SCALAR"}})",
                                     meshComma, meshCount * 2, node.positions.size(), bounds.min.x,
                                     bounds.min.y, bounds.min.z, bounds.max.x, bounds.max.y, bounds.max.z,
                                     meshCount * 2 + 1, node.indices.size());
            const usize positionsAt = buffer.size();
            const usize positionBytes = append(node.positions);
            const usize indicesAt = buffer.size();
            const usize indexBytes = append(node.indices);
            views += std::format(R"({}{{"buffer":0,"byteOffset":{},"byteLength":{}}},)"
                                 R"({{"buffer":0,"byteOffset":{},"byteLength":{}}})",
                                 meshComma, positionsAt, positionBytes, indicesAt, indexBytes);
            ++meshCount;
        }
        nodeList += "}";
    }
    REQUIRE(writeBinaryFile(folder.path() / "level.bin", buffer));
    const std::string json = std::format(
        R"({{"asset":{{"version":"2.0"}},"scene":0,"scenes":[{{"nodes":[{}]}}],"nodes":[{}],"meshes":[{}],)"
        R"("accessors":[{}],"bufferViews":[{}],"buffers":[{{"uri":"level.bin","byteLength":{}}}]}})",
        roots, nodeList, meshes, accessors, views, buffer.size());
    const std::filesystem::path path = folder.path() / "level.gltf";
    REQUIRE(writeBinaryFile(path, std::as_bytes(std::span(json))));
    return path;
}

} // namespace kay::tests
