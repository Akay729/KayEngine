// SPDX-License-Identifier: MIT
#include "kay/scene/Level.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <iterator>
#include <map>
#include <set>
#include <utility>

#include "kay/assets/CookedFile.h"
#include "kay/assets/CookedRecords.h"
#include "kay/assets/Reflection.h"
#include "kay/assets/ReflectionProbes.h"
#include "kay/core/Assert.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/io/FileSystem.h"
#include "kay/io/Json.h"
#include "kay/io/Serialize.h"
#include "kay/math/Bounds.h"
#include "kay/math/Reflection.h"

namespace kay::scene
{

KAY_REFLECT(LevelModel, "scene.LevelModel", 1,
            KAY_FIELD(guid, .description = "The name that its .meta file gives to the glTF file"),
            KAY_FIELD(path, .description = "Where the glTF file is, inside the content folder"))

KAY_REFLECT(LevelReflection, "scene.LevelReflection", 1,
            KAY_FIELD(size, .description = "Of the box whose surfaces reflect it", .unit = "m", .min = 0.01),
            KAY_FIELD(offset, .description = "From the node to where the picture is drawn from", .unit = "m",
                      .flags = FieldFlags::OmitDefault),
            KAY_FIELD(fade, .description = "How far outside the box it goes away", .unit = "m", .min = 0.0,
                      .max = 10.0),
            KAY_FIELD(side, .description = "Of its images: 0 for that of the level", .unit = "texel",
                      .choices = Self::kSides, .flags = FieldFlags::OmitDefault))

KAY_REFLECT(LevelNode, "scene.LevelNode", 1,
            KAY_FIELD(id, .description = "Its number, which no other node has", .min = 1.0),
            KAY_FIELD(parent, .description = "The id of the node it goes with; 0 for none",
                      .flags = FieldFlags::OmitDefault),
            KAY_FIELD(name, .description = "For people and for the game"),
            KAY_FIELD(position, .description = "Where it is, from its parent", .unit = "m",
                      .flags = FieldFlags::OmitDefault),
            KAY_FIELD(rotation, .description = "How it is turned: a quaternion of unit length",
                      .flags = FieldFlags::OmitDefault),
            KAY_FIELD(scale, .description = "How large it is along each of its axes",
                      .flags = FieldFlags::OmitDefault),
            KAY_FIELD(mesh, .description = "What is drawn there: a mesh of one of the models",
                      .flags = FieldFlags::OmitDefault),
            KAY_FIELD(light, .description = "The light that shines from there",
                      .flags = FieldFlags::OmitDefault),
            KAY_FIELD(mass, .description = "What it weighs, if it can be moved; 0 for what never moves",
                      .unit = "kg", .min = 0.0, .max = 50000.0, .flags = FieldFlags::OmitDefault),
            KAY_FIELD(lightmapDensity,
                      .description = "Texels of its lightmap, next to those of the level: 0 for no lightmap",
                      .min = 0.0, .max = 8.0, .flags = FieldFlags::OmitDefault),
            KAY_FIELD(bakeEmission,
                      .description = "The light that it emits is in the lightmaps: not when a lamp gives it",
                      .flags = FieldFlags::OmitDefault),
            KAY_FIELD(reflection, .description = "A picture of what is around, for what is shiny",
                      .flags = FieldFlags::OmitDefault),
            KAY_FIELD(start, .description = "Who plays starts here", .flags = FieldFlags::OmitDefault))

KAY_REFLECT(LevelCell, "scene.LevelCell", 1, KAY_FIELD(name, .description = "Without dots"),
            KAY_FIELD(min, .description = "The lowest corner of its box", .unit = "m"),
            KAY_FIELD(max, .description = "The highest corner of its box", .unit = "m"),
            KAY_FIELD(planes, .description = "Its sides, when it is not the box itself",
                      .flags = FieldFlags::OmitDefault),
            KAY_FIELD(probeSpacing, .description = "Between its light probes: 0 for that of the level",
                      .unit = "m", .min = 0.0f, .max = LevelProbes::kMaxSpacing,
                      .flags = FieldFlags::OmitDefault))

KAY_REFLECT(LevelPortal, "scene.LevelPortal", 1, KAY_FIELD(name, .description = "For logs and tools"),
            KAY_FIELD(from, .description = "The cell on one side"),
            KAY_FIELD(to, .description = "The cell on the other side"),
            KAY_FIELD(corners, .description = "Around it, in order", .unit = "m"))

KAY_REFLECT(LevelSetting, "scene.LevelSetting", 1, KAY_FIELD(name, .description = "Of the variable"),
            KAY_FIELD(value, .description = "As one types it in the console"))

KAY_REFLECT(LevelLightmaps, "scene.LevelLightmaps", 1,
            KAY_FIELD(texelsPerMeter, .description = "How fine the lightmaps are", .unit = "1/m",
                      .min = Self::kMinTexelsPerMeter, .max = Self::kMaxTexelsPerMeter),
            KAY_FIELD(pageSide, .description = "Side of their textures, at most", .unit = "texel",
                      .choices = Self::kPageSides))

KAY_REFLECT(LevelProbes, "scene.LevelProbes", 1,
            KAY_FIELD(spacing, .description = "From one light probe to the next", .unit = "m",
                      .min = Self::kMinSpacing, .max = Self::kMaxSpacing))

KAY_REFLECT(LevelReflections, "scene.LevelReflections", 1,
            KAY_FIELD(perCell, .description = "One for each cell, besides those of the nodes"),
            KAY_FIELD(side, .description = "Of the six images of each", .unit = "texel",
                      .choices = assets::kReflectionSides))

KAY_REFLECT(Level, "scene.Level", 1,
            KAY_FIELD(lightmaps, .description = "The textures with the light computed ahead",
                      .flags = FieldFlags::OmitDefault),
            KAY_FIELD(probes, .description = "The same light in its space, for what moves",
                      .flags = FieldFlags::OmitDefault),
            KAY_FIELD(reflections, .description = "Pictures of what is around, for what is shiny",
                      .flags = FieldFlags::OmitDefault),
            KAY_FIELD(models, .description = "The glTF files that its meshes come from"),
            KAY_FIELD(settings, .description = "The variables of the engine that it changes"),
            KAY_FIELD(nodes, .description = "What there is, the parents before their children"),
            KAY_FIELD(cells, .description = "Its rooms and its corridors"),
            KAY_FIELD(portals, .description = "The openings between them"))

namespace
{

// How far the length of a rotation can be from 1: what the digits of a file lose, and more.
constexpr f32 kRotationTolerance = 0.01f;
// As the importer accepts them (assets::Cell).
constexpr usize kMaxCellPlanes = 64;

[[nodiscard]] std::array<f32, 16> toColumns(const math::Mat4& matrix)
{
    std::array<f32, 16> values{};
    for (int column = 0; column < 4; ++column)
    {
        for (int row = 0; row < 4; ++row)
        {
            values[static_cast<usize>(4 * column + row)] = matrix[column][row];
        }
    }
    return values;
}

[[nodiscard]] std::string nodeProblem(const LevelNode& node, const std::set<u32>& before)
{
    if (before.contains(node.id))
    {
        return "another node has the same id";
    }
    if (node.parent != 0 && !before.contains(node.parent))
    {
        return std::format("its parent, {}, is not before it in the level", node.parent);
    }
    if (std::abs(glm::length(node.rotation) - 1.0f) > kRotationTolerance)
    {
        return "its rotation is not a quaternion of unit length";
    }
    if (node.light && node.light->innerConeAngle > node.light->outerConeAngle)
    {
        return "its light starts to fade after its end";
    }
    if (node.reflection &&
        glm::any(glm::greaterThan(glm::abs(node.reflection->offset), node.reflection->size * 0.5f)))
    {
        return "its reflection probe looks from outside its box";
    }
    return {};
}

[[nodiscard]] std::string cellProblem(const LevelCell& cell, const std::map<std::string, u32>& before)
{
    if (cell.name.empty() || cell.name.find('.') != std::string::npos)
    {
        return "the name of a cell cannot be empty or have dots";
    }
    if (before.contains(cell.name))
    {
        return "another cell has the same name";
    }
    if (!(cell.min.x < cell.max.x && cell.min.y < cell.max.y && cell.min.z < cell.max.z))
    {
        return "its box is empty";
    }
    if (cell.probeSpacing > 0.0f && cell.probeSpacing < LevelProbes::kMinSpacing)
    {
        return std::format("its light probes cannot be less than {} m apart", LevelProbes::kMinSpacing);
    }
    if (cell.planes.size() > kMaxCellPlanes || (!cell.planes.empty() && cell.planes.size() < 4))
    {
        return std::format("{} planes do not make a cell: it takes from 4 to {}, or none for the box",
                           cell.planes.size(), kMaxCellPlanes);
    }
    for (const math::Vec4& plane : cell.planes)
    {
        if (std::abs(glm::length(math::Vec3(plane)) - 1.0f) > kRotationTolerance)
        {
            return "the normal of a plane is not of unit length";
        }
    }
    return {};
}

[[nodiscard]] std::string portalProblem(const LevelPortal& portal, const std::map<std::string, u32>& cells)
{
    for (const std::string& cell : {portal.from, portal.to})
    {
        if (!cells.contains(cell))
        {
            return std::format("there is no cell '{}'", cell);
        }
    }
    if (portal.from == portal.to)
    {
        return "it joins a cell with itself";
    }
    return portal.corners.size() < 3 ? "it has fewer than three corners" : std::string();
}

[[nodiscard]] std::map<std::string, u32> cellNumbers(const Level& level)
{
    std::map<std::string, u32> numbers;
    for (const LevelCell& cell : level.cells)
    {
        numbers.emplace(cell.name, static_cast<u32>(numbers.size()));
    }
    return numbers;
}

// The six sides of a box, as planes that look inside.
[[nodiscard]] std::vector<math::Plane> boxPlanes(const math::Vec3& min, const math::Vec3& max)
{
    std::vector<math::Plane> planes;
    for (int axis = 0; axis < 3; ++axis)
    {
        math::Vec3 normal(0.0f);
        normal[axis] = 1.0f;
        planes.push_back({normal, -min[axis]});
        planes.push_back({-normal, max[axis]});
    }
    return planes;
}

void addCells(const Level& level, assets::SceneAsset& asset)
{
    for (const LevelCell& source : level.cells)
    {
        assets::Cell& cell = asset.cells.emplace_back();
        cell.name = source.name;
        cell.bounds.min = source.min;
        cell.bounds.max = source.max;
        for (const math::Vec4& plane : source.planes)
        {
            cell.planes.push_back({math::Vec3(plane), plane.w});
        }
        if (cell.planes.empty())
        {
            cell.planes = boxPlanes(source.min, source.max);
        }
    }
    const std::map<std::string, u32> numbers = cellNumbers(level);
    for (const LevelPortal& portal : level.portals)
    {
        asset.portals.push_back(
            {portal.name, {numbers.at(portal.from), numbers.at(portal.to)}, portal.corners});
    }
}

// Adds to `whole` the meshes, the materials and the images of `model`, whose indices follow them.
void addModel(assets::CookedScene& whole, assets::CookedScene model)
{
    const auto firstMaterial = static_cast<u32>(whole.asset.materials.size());
    const auto firstImage = static_cast<u32>(whole.asset.images.size());
    KAY_ASSERT(model.firstMaterials.empty() && model.meshes.size() == model.asset.meshes.size());
    for (usize i = 0; i < model.meshes.size(); ++i)
    {
        assets::SceneMesh& mesh = whole.asset.meshes.emplace_back(std::move(model.asset.meshes[i]));
        for (assets::MeshPart& part : mesh.parts)
        {
            part.material += part.material != assets::kNoIndex ? firstMaterial : 0;
        }
        whole.meshes.push_back(model.meshes[i]);
        whole.firstMaterials.push_back(firstMaterial);
    }
    for (assets::Material& source : model.asset.materials)
    {
        assets::Material& material = whole.asset.materials.emplace_back(std::move(source));
        for (u32* const texture :
             {&material.baseColorTexture, &material.metallicRoughnessTexture, &material.normalTexture,
              &material.occlusionTexture, &material.emissiveTexture})
        {
            *texture += *texture != assets::kNoIndex ? firstImage : 0;
        }
    }
    std::ranges::move(model.asset.images, std::back_inserter(whole.asset.images));
    whole.images.insert(whole.images.end(), model.images.begin(), model.images.end());
}

} // namespace

void LevelNode::setPose(const math::Pose& pose)
{
    position = pose.position;
    rotation = pose.rotation;
    scale = pose.scale;
}

std::string findProblem(const Level& level)
{
    if (std::string invalid = findInvalid(typeOf<Level>(), &level); !invalid.empty())
    {
        return invalid;
    }
    std::set<Guid> models;
    for (const LevelModel& model : level.models)
    {
        if (!model.guid.isValid() || !models.insert(model.guid).second)
        {
            return std::format("the model '{}' has no guid, or is there twice", model.path);
        }
    }
    std::set<u32> ids;
    for (const LevelNode& node : level.nodes)
    {
        if (const std::string problem = nodeProblem(node, ids); !problem.empty())
        {
            return std::format("the node {} ('{}'): {}", node.id, node.name, problem);
        }
        ids.insert(node.id);
    }
    std::map<std::string, u32> cells;
    for (const LevelCell& cell : level.cells)
    {
        if (const std::string problem = cellProblem(cell, cells); !problem.empty())
        {
            return std::format("the cell '{}': {}", cell.name, problem);
        }
        cells.emplace(cell.name, static_cast<u32>(cells.size()));
    }
    for (const LevelPortal& portal : level.portals)
    {
        if (const std::string problem = portalProblem(portal, cells); !problem.empty())
        {
            return std::format("the portal '{}': {}", portal.name, problem);
        }
    }
    return {};
}

std::optional<Level> levelFromText(std::string_view text, std::string_view name)
{
    const std::optional<io::Json> json = io::Json::parse(text, name);
    std::optional<Level> level = json ? io::fromJson<Level>(*json, name) : std::nullopt;
    if (!level)
    {
        return std::nullopt; // logged
    }
    if (const std::string problem = findProblem(*level); !problem.empty())
    {
        logError("Cannot read {}: {}", name, problem);
        return std::nullopt;
    }
    return level;
}

std::optional<std::string> levelToText(const Level& level)
{
    if (const std::string problem = findProblem(level); !problem.empty())
    {
        logError("Cannot write the level: {}", problem);
        return std::nullopt;
    }
    return io::toJson(level).toText();
}

std::optional<Level> readCookedLevel(std::span<const std::byte> file, std::string_view name)
{
    KAY_PROFILE_ZONE("Read cooked level");
    const std::optional<assets::CookedReader> reader =
        assets::CookedReader::open(file, assets::CookedKind::Level, name);
    if (!reader)
    {
        return std::nullopt; // logged
    }
    const assets::CookedSection* const section =
        reader->find(static_cast<u32>(assets::CookedLevelSection::Level));
    if (section == nullptr)
    {
        logError("Cannot read {}: there is no level in it", name);
        return std::nullopt;
    }
    std::optional<Level> level = io::fromBinary<Level>(reader->bytes(*section), name);
    if (!level)
    {
        return std::nullopt; // logged
    }
    if (const std::string problem = findProblem(*level); !problem.empty())
    {
        logError("Cannot read {}: {}", name, problem);
        return std::nullopt;
    }
    return level;
}

std::optional<Level> openCookedLevel(const io::FileSystem& files, std::string_view folder, const Guid& guid)
{
    const std::string path =
        std::format("{}/{}", folder, assets::cookedFileName(guid, assets::CookedKind::Level));
    const std::optional<std::vector<std::byte>> file = files.readFile(path);
    return file ? readCookedLevel(*file, path) : std::nullopt; // both have logged why
}

std::optional<assets::CookedScene> buildLevel(const Level& level, std::vector<assets::CookedScene> models,
                                              std::string_view name)
{
    KAY_PROFILE_ZONE("Build level");
    KAY_ASSERT(models.size() == level.models.size());
    assets::CookedScene whole;
    for (assets::CookedScene& model : models)
    {
        addModel(whole, std::move(model));
    }
    std::map<Guid, u32> meshes;
    for (u32 i = 0; i < whole.meshes.size(); ++i)
    {
        meshes.emplace(whole.meshes[i], i);
    }
    std::map<u32, u32> places; // of the nodes, by id
    whole.asset.nodes.reserve(level.nodes.size());
    for (const LevelNode& source : level.nodes)
    {
        assets::Node& node = whole.asset.nodes.emplace_back();
        node.name = source.name;
        node.mass = source.mass;
        node.lightmap = source.id;
        math::Mat4 world = source.pose().matrix();
        node.localTransform = toColumns(world);
        if (source.parent != 0)
        {
            node.parent = places.at(source.parent);
            world = math::matrixFromColumns(whole.asset.nodes[node.parent].worldTransform) * world;
        }
        node.worldTransform = toColumns(world);
        places.emplace(source.id, static_cast<u32>(places.size()));
        if (source.mesh.isValid())
        {
            const auto mesh = meshes.find(source.mesh);
            if (mesh == meshes.end())
            {
                logError("{}: the node {} ('{}') has the mesh {}, which none of its models has", name,
                         source.id, source.name, toString(source.mesh));
                return std::nullopt;
            }
            node.mesh = mesh->second;
        }
        if (source.light)
        {
            node.light = static_cast<u32>(whole.asset.lights.size());
            whole.asset.lights.push_back(*source.light);
            whole.asset.lights.back().name = source.name;
        }
    }
    addCells(level, whole.asset);
    return whole;
}

std::optional<assets::CookedScene> openLevelParts(const io::FileSystem& files, std::string_view folder,
                                                  const Level& level, std::string_view name)
{
    std::vector<assets::CookedScene> models;
    for (const LevelModel& model : level.models)
    {
        std::optional<assets::CookedScene> opened = assets::openCookedScene(files, folder, model.guid);
        if (!opened)
        {
            logError("{}: its model {} cannot be opened", name, model.path); // after the reason
            return std::nullopt;
        }
        models.push_back(std::move(*opened));
    }
    return buildLevel(level, std::move(models), name);
}

u32 applySettings(const Level& level, CVarRegistry& variables)
{
    u32 changed = 0;
    for (const LevelSetting& setting : level.settings)
    {
        const CVar* const variable = variables.find(setting.name);
        if (variable == nullptr || hasFlag(variable->flags(), CVarFlags::Saved))
        {
            logWarn("The level cannot set '{}': {}", setting.name,
                    variable == nullptr ? "there is no such variable" : "it is up to the user");
            continue;
        }
        if (variable->value() != variable->defaultValue())
        {
            logInfo("'{}' stays as it was chosen, and not as the level wants it", setting.name);
            continue;
        }
        const CVarReply reply = variables.setFromText(setting.name, setting.value);
        if (!reply.succeeded)
        {
            logWarn("The level cannot set '{}' to '{}': {}", setting.name, setting.value, reply.text);
            continue;
        }
        ++changed;
    }
    return changed;
}

std::optional<usize> findNode(const Level& level, u32 id)
{
    const auto node = std::ranges::find(level.nodes, id, &LevelNode::id);
    return node == level.nodes.end() ? std::nullopt
                                     : std::optional(static_cast<usize>(node - level.nodes.begin()));
}

u32 unusedId(const Level& level)
{
    u32 largest = 0;
    for (const LevelNode& node : level.nodes)
    {
        largest = std::max(largest, node.id);
    }
    return largest + 1;
}

} // namespace kay::scene
