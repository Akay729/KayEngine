// SPDX-License-Identifier: MIT
// loadGltf: a glTF 2.0 file, parsed by cgltf (Cgltf.h), turned into a SceneAsset.
#include "kay/assets/SceneAsset.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Cgltf.h"
#include "kay/core/Assert.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/Memory.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::assets
{
namespace
{

using Vector3 = std::array<f32, 3>;

// The extensions a file may require. Any other required extension makes the load fail. KHR_mesh_quantization
// needs nothing more than cgltf's unpacking of normalized integers.
constexpr std::array<std::string_view, 3> kReadableRequiredExtensions = {
    "KHR_lights_punctual", "KHR_materials_emissive_strength", "KHR_mesh_quantization"};

[[nodiscard]] std::string_view describe(cgltf_result result)
{
    switch (result)
    {
        case cgltf_result_success:
            return "success";
        case cgltf_result_data_too_short:
            return "the file is truncated";
        case cgltf_result_unknown_format:
            return "it is not a glTF or GLB file";
        case cgltf_result_invalid_json:
            return "invalid JSON";
        case cgltf_result_invalid_gltf:
            return "invalid glTF";
        case cgltf_result_invalid_options:
            return "invalid options";
        case cgltf_result_file_not_found:
            return "a file cannot be read";
        case cgltf_result_io_error:
            return "read error";
        case cgltf_result_out_of_memory:
            return "out of memory";
        case cgltf_result_legacy_gltf:
            return "it is glTF 1.0, and only glTF 2.0 is read";
        case cgltf_result_max_enum:
            break;
    }
    return "unknown error";
}

[[nodiscard]] std::string_view describe(cgltf_primitive_type type)
{
    switch (type)
    {
        case cgltf_primitive_type_points:
            return "points";
        case cgltf_primitive_type_lines:
            return "lines";
        case cgltf_primitive_type_line_loop:
            return "a line loop";
        case cgltf_primitive_type_line_strip:
            return "a line strip";
        case cgltf_primitive_type_triangles:
            return "triangles";
        case cgltf_primitive_type_triangle_strip:
            return "a triangle strip";
        case cgltf_primitive_type_triangle_fan:
            return "a triangle fan";
        case cgltf_primitive_type_invalid:
        case cgltf_primitive_type_max_enum:
            break;
    }
    return "an unknown topology";
}

// A path that cgltf passes as UTF-8. Going through char8_t keeps it correct on Windows too.
[[nodiscard]] std::filesystem::path pathFromUtf8(const char* utf8)
{
    return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(utf8)));
}

// cgltf reads the .gltf or .glb and its buffers through these two callbacks. Files are read with
// readBinaryFile, which takes UTF-8 paths on every system and logs which file is missing. The data is
// allocated with malloc and freed by `releaseFile`, which cgltf calls for everything `readFile` returned.
cgltf_result readFile(const cgltf_memory_options* /*memory*/, const cgltf_file_options* /*file*/,
                      const char* path, cgltf_size* size, void** data)
{
    const std::optional<std::vector<std::byte>> bytes = readBinaryFile(pathFromUtf8(path));
    if (!bytes.has_value())
    {
        return cgltf_result_file_not_found;
    }
    void* const copy = std::malloc(std::max<usize>(bytes->size(), 1));
    if (copy == nullptr)
    {
        return cgltf_result_out_of_memory;
    }
    if (!bytes->empty())
    {
        std::memcpy(copy, bytes->data(), bytes->size());
    }
    *size = bytes->size();
    *data = copy;
    return cgltf_result_success;
}

void releaseFile(const cgltf_memory_options* /*memory*/, const cgltf_file_options* /*file*/, void* data)
{
    std::free(data);
}

struct DataDeleter
{
    void operator()(cgltf_data* data) const { cgltf_free(data); }
};
using DataPointer = std::unique_ptr<cgltf_data, DataDeleter>;

// A string of the file, which cgltf leaves as the JSON writes it: \" for a quote, \u00e8 for an è.
[[nodiscard]] std::string decodeString(const char* json)
{
    std::string text = json;
    text.resize(cgltf_decode_string(text.data()));
    return text;
}

// The name of a glTF object, or "<kind> <index>" when it has none.
[[nodiscard]] std::string nameOr(const char* name, std::string_view kind, cgltf_size index)
{
    if (name != nullptr && name[0] != '\0')
    {
        return decodeString(name);
    }
    return std::format("{} {}", kind, index);
}

// Logs every extension the file requires but the loader does not read; true when there is none.
[[nodiscard]] bool checkRequiredExtensions(const cgltf_data& data, std::string_view path)
{
    bool readable = true;
    for (cgltf_size i = 0; i < data.extensions_required_count; ++i)
    {
        const std::string_view extension = data.extensions_required[i];
        if (std::find(kReadableRequiredExtensions.begin(), kReadableRequiredExtensions.end(), extension) ==
            kReadableRequiredExtensions.end())
        {
            logError("Cannot load {}: it requires the glTF extension {}, which the engine does not read",
                     path, extension);
            readable = false;
        }
    }
    return readable;
}

// Loads the images the materials use into SceneAsset::images: each image of the file once for each color
// space it is used in. In two steps, so that the decoding can run in parallel: the materials ask for their
// textures (texture), which gives each image a request number, in the order of first use; then decode loads
// them all and gives each request its index in SceneAsset::images, as one-by-one loading would.
class ImageLoader
{
public:
    ImageLoader(const cgltf_data& data, std::filesystem::path folder)
        : m_data(data), m_folder(std::move(folder))
    {
    }

    // The request number of the image of `view` in `colorSpace`, the same for every use of that image in
    // that color space; kNoIndex when the view has no texture or its image cannot be used. `material` and
    // `slot` name the use in the log.
    [[nodiscard]] u32 texture(const cgltf_texture_view& view, ColorSpace colorSpace,
                              std::string_view material, std::string_view slot)
    {
        if (view.texture == nullptr)
        {
            return kNoIndex;
        }
        const cgltf_texture& texture = *view.texture;
        if (texture.image == nullptr)
        {
            // Only a KTX2 (KHR_texture_basisu) or WebP (EXT_texture_webp) image, without a PNG or JPEG
            // fallback.
            logWarn(
                "Material '{}': its {} texture has no PNG or JPEG image (KTX2 and WebP are not read): it is "
                "left out",
                material, slot);
            return kNoIndex;
        }
        if (view.texcoord != 0)
        {
            logWarn(
                "Material '{}': its {} texture uses TEXCOORD_{}, but meshes keep TEXCOORD_0 only: it is read "
                "with TEXCOORD_0",
                material, slot, view.texcoord);
        }
        if (view.has_transform)
        {
            logWarn("Material '{}': the transform of its {} texture (KHR_texture_transform) is ignored",
                    material, slot);
        }

        const cgltf_size imageIndex = cgltf_image_index(&m_data, texture.image);
        const auto [entry, firstUse] =
            m_requested.try_emplace({imageIndex, colorSpace}, static_cast<u32>(m_requests.size()));
        if (firstUse)
        {
            m_requests.push_back(Request{texture.image, colorSpace, imageName(*texture.image, imageIndex),
                                         std::string(material), std::string(slot)});
        }
        return entry->second;
    }

    // Decodes the images asked for, with `jobs` one job each, and appends to `images` those that load, in
    // the order of the requests. Returns the index in `images` of each request, kNoIndex for the images that
    // could not be loaded, which are logged.
    [[nodiscard]] std::vector<u32> decode(JobSystem* jobs, std::vector<SceneImage>& images) const
    {
        KAY_PROFILE_ZONE("Decode images");
        std::vector<std::optional<Image>> decoded(m_requests.size());
        const auto decodeRange = [&](u32 begin, u32 end, u32)
        {
            for (u32 i = begin; i < end; ++i)
            {
                const Request& request = m_requests[i];
                decoded[i] = load(*request.image, request.name, request.colorSpace);
            }
        };
        const auto count = static_cast<u32>(m_requests.size());
        if (jobs != nullptr && count > 1)
        {
            jobs->parallelFor(count, 1, decodeRange);
        }
        else
        {
            decodeRange(0, count, 0);
        }
        std::vector<u32> indices(m_requests.size(), kNoIndex);
        for (usize i = 0; i < m_requests.size(); ++i)
        {
            const Request& request = m_requests[i];
            if (!decoded[i].has_value())
            {
                logError("Material '{}': its {} texture, image '{}', is left out", request.material,
                         request.slot, request.name);
                continue;
            }
            indices[i] = static_cast<u32>(images.size());
            images.push_back(SceneImage{request.name, std::move(*decoded[i])});
        }
        return indices;
    }

private:
    // An image to load, with the first use that asked for it, for the log.
    struct Request
    {
        const cgltf_image* image = nullptr;
        ColorSpace colorSpace = ColorSpace::Srgb;
        std::string name;
        std::string material;
        std::string slot;
    };

    [[nodiscard]] static std::string imageName(const cgltf_image& image, cgltf_size index)
    {
        if (image.name != nullptr && image.name[0] != '\0')
        {
            return decodeString(image.name);
        }
        if (image.uri != nullptr && !std::string_view(image.uri).starts_with("data:"))
        {
            return toUtf8String(pathFromUtf8(decodeString(image.uri).c_str()).filename());
        }
        return std::format("image {}", index);
    }

    // Safe on several threads at once: it only reads the parsed file.
    [[nodiscard]] std::optional<Image> load(const cgltf_image& image, const std::string& name,
                                            ColorSpace colorSpace) const
    {
        ImageLoadOptions options;
        options.colorSpace = colorSpace;
        if (image.buffer_view != nullptr)
        {
            // Inside a .glb: the PNG or JPEG file is in the binary buffer.
            const u8* const bytes = cgltf_buffer_view_data(image.buffer_view);
            if (bytes == nullptr)
            {
                logError("Image '{}': its buffer view has no data", name);
                return std::nullopt;
            }
            return decodeImage(std::as_bytes(std::span(bytes, image.buffer_view->size)), name, options);
        }
        if (image.uri == nullptr)
        {
            logError("Image '{}' has neither a file nor a buffer view", name);
            return std::nullopt;
        }
        if (std::string_view(image.uri).starts_with("data:"))
        {
            logError("Image '{}' is embedded in the .gltf as a data URI, which is not read: keep images in "
                     "separate files, or use a .glb",
                     name);
            return std::nullopt;
        }
        // A URI relative to the folder of the .gltf, with %-escapes such as %20 for a space.
        std::string relative = decodeString(image.uri);
        relative.resize(cgltf_decode_uri(relative.data()));
        return loadImage(m_folder / pathFromUtf8(relative.c_str()), options);
    }

    const cgltf_data& m_data;
    std::filesystem::path m_folder; // of the .gltf file: image URIs are relative to it
    std::vector<Request> m_requests;
    // Image of the file and color space, to its request number.
    std::map<std::pair<cgltf_size, ColorSpace>, u32> m_requested;
};

// The texture indices of `material`, from request numbers of the ImageLoader to indices in
// SceneAsset::images.
void resolveTextures(Material& material, const std::vector<u32>& indices)
{
    for (u32* texture : {&material.baseColorTexture, &material.metallicRoughnessTexture,
                         &material.normalTexture, &material.occlusionTexture, &material.emissiveTexture})
    {
        if (*texture != kNoIndex)
        {
            *texture = indices[*texture];
        }
    }
}

[[nodiscard]] Material convertMaterial(const cgltf_material& source, std::string name, ImageLoader& images)
{
    Material material;
    material.name = std::move(name);
    // cgltf fills in glTF's defaults when the file has no pbrMetallicRoughness.
    const cgltf_pbr_metallic_roughness& pbr = source.pbr_metallic_roughness;
    std::copy_n(pbr.base_color_factor, material.baseColorFactor.size(), material.baseColorFactor.begin());
    material.metallicFactor = pbr.metallic_factor;
    material.roughnessFactor = pbr.roughness_factor;
    if (source.has_pbr_metallic_roughness)
    {
        material.baseColorTexture =
            images.texture(pbr.base_color_texture, ColorSpace::Srgb, material.name, "base color");
        material.metallicRoughnessTexture = images.texture(pbr.metallic_roughness_texture, ColorSpace::Linear,
                                                           material.name, "metallic-roughness");
    }
    else if (source.has_pbr_specular_glossiness)
    {
        logWarn(
            "Material '{}' is specular-glossiness only (KHR_materials_pbrSpecularGlossiness), which is not "
            "read: it gets the default metallic-roughness values",
            material.name);
    }
    // A texture view's scale is 1 by default only when the view exists.
    material.normalTexture =
        images.texture(source.normal_texture, ColorSpace::Linear, material.name, "normal");
    material.normalScale = source.normal_texture.texture != nullptr ? source.normal_texture.scale : 1.0f;
    material.occlusionTexture =
        images.texture(source.occlusion_texture, ColorSpace::Linear, material.name, "occlusion");
    material.occlusionStrength =
        source.occlusion_texture.texture != nullptr ? source.occlusion_texture.scale : 1.0f;
    std::copy_n(source.emissive_factor, material.emissiveFactor.size(), material.emissiveFactor.begin());
    material.emissiveStrength =
        source.has_emissive_strength ? source.emissive_strength.emissive_strength : 1.0f;
    material.emissiveTexture =
        images.texture(source.emissive_texture, ColorSpace::Srgb, material.name, "emissive");
    switch (source.alpha_mode)
    {
        case cgltf_alpha_mode_mask:
            material.alphaMode = AlphaMode::Mask;
            break;
        case cgltf_alpha_mode_blend:
            material.alphaMode = AlphaMode::Blend;
            break;
        case cgltf_alpha_mode_opaque:
        case cgltf_alpha_mode_max_enum:
            material.alphaMode = AlphaMode::Opaque;
            break;
    }
    material.alphaCutoff = source.alpha_cutoff;
    material.doubleSided = source.double_sided != 0;
    return material;
}

// Every value of an accessor as floats, normalized integers and sparse values included.
[[nodiscard]] std::vector<f32> readFloats(const cgltf_accessor& accessor)
{
    std::vector<f32> values(accessor.count * cgltf_num_components(accessor.type));
    const cgltf_size written = cgltf_accessor_unpack_floats(&accessor, values.data(), values.size());
    values.resize(written);
    return values;
}

[[nodiscard]] Vector3 normalized(Vector3 vector)
{
    const f32 length = std::sqrt(vector[0] * vector[0] + vector[1] * vector[1] + vector[2] * vector[2]);
    if (length > 0.0f)
    {
        for (f32& component : vector)
        {
            component /= length;
        }
    }
    return vector;
}

// The unit normal of the counter-clockwise triangle (a, b, c); +Z for a degenerate triangle, which covers no
// pixel anyway.
[[nodiscard]] Vector3 faceNormal(const Vector3& a, const Vector3& b, const Vector3& c)
{
    const Vector3 ab = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const Vector3 ac = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    const Vector3 cross = {ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2],
                           ab[0] * ac[1] - ab[1] * ac[0]};
    const Vector3 normal = normalized(cross);
    if (normal[0] == 0.0f && normal[1] == 0.0f && normal[2] == 0.0f)
    {
        return {0.0f, 0.0f, 1.0f};
    }
    return normal;
}

// Appends the triangles of one glTF primitive to `mesh` as a part. Logs a warning and appends nothing when
// the primitive cannot be used.
void appendPrimitive(const cgltf_data& data, const cgltf_primitive& primitive, cgltf_size primitiveIndex,
                     const std::vector<Material>& materials, SceneMesh& mesh)
{
    if (primitive.type != cgltf_primitive_type_triangles)
    {
        logWarn("Mesh '{}': primitive {} is {}, not a list of triangles: it is skipped", mesh.name,
                primitiveIndex, describe(primitive.type));
        return;
    }
    const cgltf_accessor* const positions = cgltf_find_accessor(&primitive, cgltf_attribute_type_position, 0);
    if (positions == nullptr || cgltf_num_components(positions->type) != 3)
    {
        logWarn("Mesh '{}': primitive {} has no positions: it is skipped", mesh.name, primitiveIndex);
        return;
    }
    const usize vertexCount = positions->count;
    if (mesh.vertices.size() + vertexCount * 3 > std::numeric_limits<u32>::max())
    {
        logWarn("Mesh '{}': primitive {} has too many vertices for 32-bit indices: it is skipped", mesh.name,
                primitiveIndex);
        return;
    }
    // An attribute of TEXCOORD_0 and the like, when it has the right type and one value per vertex.
    const auto attribute = [&](cgltf_attribute_type type, cgltf_size components,
                               std::string_view attributeName) -> const cgltf_accessor*
    {
        const cgltf_accessor* const accessor = cgltf_find_accessor(&primitive, type, 0);
        if (accessor == nullptr)
        {
            return nullptr;
        }
        if (cgltf_num_components(accessor->type) != components || accessor->count != vertexCount)
        {
            logWarn("Mesh '{}': the {} of primitive {} do not match its vertices: they are ignored",
                    mesh.name, attributeName, primitiveIndex);
            return nullptr;
        }
        return accessor;
    };
    const cgltf_accessor* const normals = attribute(cgltf_attribute_type_normal, 3, "normals");
    // Without normals glTF asks for flat normals, and for the tangents, if any, to be ignored.
    const cgltf_accessor* const tangents =
        normals != nullptr ? attribute(cgltf_attribute_type_tangent, 4, "tangents") : nullptr;
    const cgltf_accessor* const uvs = attribute(cgltf_attribute_type_texcoord, 2, "uvs");

    // The indices of the triangles: from the primitive, or 0, 1, 2, ... when it has none.
    std::vector<u32> indices;
    if (primitive.indices != nullptr)
    {
        if (primitive.indices->is_sparse || primitive.indices->buffer_view == nullptr)
        {
            logWarn("Mesh '{}': the indices of primitive {} are sparse or have no data: it is skipped",
                    mesh.name, primitiveIndex);
            return;
        }
        indices.resize(primitive.indices->count);
        for (usize i = 0; i < indices.size(); ++i)
        {
            const cgltf_size index = cgltf_accessor_read_index(primitive.indices, i);
            if (index >= vertexCount)
            {
                logWarn("Mesh '{}': primitive {} has an index past its vertices: it is skipped", mesh.name,
                        primitiveIndex);
                return;
            }
            indices[i] = static_cast<u32>(index);
        }
    }
    else
    {
        indices.resize(vertexCount);
        std::iota(indices.begin(), indices.end(), 0u);
    }
    if (const usize extra = indices.size() % 3; extra != 0)
    {
        logWarn("Mesh '{}': primitive {} ends with {} indices that make no triangle: they are dropped",
                mesh.name, primitiveIndex, extra);
        indices.resize(indices.size() - extra);
    }
    if (indices.empty())
    {
        logWarn("Mesh '{}': primitive {} has no triangles: it is skipped", mesh.name, primitiveIndex);
        return;
    }

    const std::vector<f32> positionValues = readFloats(*positions);
    const std::vector<f32> normalValues = normals != nullptr ? readFloats(*normals) : std::vector<f32>{};
    const std::vector<f32> tangentValues = tangents != nullptr ? readFloats(*tangents) : std::vector<f32>{};
    const std::vector<f32> uvValues = uvs != nullptr ? readFloats(*uvs) : std::vector<f32>{};
    if (positionValues.size() != vertexCount * 3 ||
        (normals != nullptr && normalValues.size() != vertexCount * 3) ||
        (tangents != nullptr && tangentValues.size() != vertexCount * 4) ||
        (uvs != nullptr && uvValues.size() != vertexCount * 2))
    {
        logWarn("Mesh '{}': the vertex data of primitive {} cannot be read: it is skipped", mesh.name,
                primitiveIndex);
        return;
    }
    const auto vertexAt = [&](usize i)
    {
        MeshVertex vertex{}; // zero uv and tangent unless the file has them
        std::copy_n(positionValues.begin() + static_cast<std::ptrdiff_t>(i * 3), 3, vertex.position.begin());
        if (normals != nullptr)
        {
            Vector3 normal{};
            std::copy_n(normalValues.begin() + static_cast<std::ptrdiff_t>(i * 3), 3, normal.begin());
            vertex.normal = normalized(normal);
        }
        if (tangents != nullptr)
        {
            Vector3 direction{};
            std::copy_n(tangentValues.begin() + static_cast<std::ptrdiff_t>(i * 4), 3, direction.begin());
            direction = normalized(direction);
            const f32 handedness = tangentValues[i * 4 + 3] < 0.0f ? -1.0f : 1.0f;
            vertex.tangent = {direction[0], direction[1], direction[2], handedness};
        }
        if (uvs != nullptr)
        {
            std::copy_n(uvValues.begin() + static_cast<std::ptrdiff_t>(i * 2), 2, vertex.uv.begin());
        }
        return vertex;
    };

    MeshPart part;
    part.firstIndex = static_cast<u32>(mesh.indices.size());
    part.indexCount = static_cast<u32>(indices.size());
    if (primitive.material != nullptr)
    {
        part.material = static_cast<u32>(cgltf_material_index(&data, primitive.material));
    }
    if (normals != nullptr)
    {
        const auto base = static_cast<u32>(mesh.vertices.size());
        for (usize i = 0; i < vertexCount; ++i)
        {
            mesh.vertices.push_back(vertexAt(i));
        }
        for (const u32 index : indices)
        {
            mesh.indices.push_back(base + index);
        }
    }
    else
    {
        // Flat normals: every triangle gets three vertices of its own, with the normal of its plane.
        for (usize first = 0; first < indices.size(); first += 3)
        {
            std::array<MeshVertex, 3> corners = {vertexAt(indices[first]), vertexAt(indices[first + 1]),
                                                 vertexAt(indices[first + 2])};
            const Vector3 normal = faceNormal(corners[0].position, corners[1].position, corners[2].position);
            for (MeshVertex& corner : corners)
            {
                corner.normal = normal;
                mesh.indices.push_back(static_cast<u32>(mesh.vertices.size()));
                mesh.vertices.push_back(corner);
            }
        }
    }
    mesh.parts.push_back(part);

    if (tangents == nullptr && part.material != kNoIndex &&
        materials[part.material].normalTexture != kNoIndex)
    {
        logWarn("Mesh '{}': material '{}' has a normal map, but primitive {} has no tangents, so the map "
                "cannot be used: export the mesh with its tangents (Blender's glTF exporter has a Tangents "
                "option among the mesh options)",
                mesh.name, materials[part.material].name, primitiveIndex);
    }
}

// Whether the JSON text `extras` has `"key": true`. A plain search, enough for the files saveLights writes
// and for a flag added by hand: a key of the same name in a nested object counts too.
[[nodiscard]] bool extrasFlag(std::string_view extras, std::string_view key)
{
    const std::string quoted = std::format("\"{}\"", key);
    const auto isSpace = [](char c)
    {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    };
    for (usize at = extras.find(quoted); at != std::string_view::npos; at = extras.find(quoted, at + 1))
    {
        usize i = at + quoted.size();
        while (i < extras.size() && isSpace(extras[i]))
        {
            ++i;
        }
        if (i < extras.size() && extras[i] == ':')
        {
            ++i;
            while (i < extras.size() && isSpace(extras[i]))
            {
                ++i;
            }
            return extras.substr(i, 4) == "true";
        }
    }
    return false;
}

[[nodiscard]] Light convertLight(const cgltf_light& source, std::string name)
{
    Light light;
    light.name = std::move(name);
    switch (source.type)
    {
        case cgltf_light_type_directional:
            light.type = LightType::Directional;
            break;
        case cgltf_light_type_spot:
            light.type = LightType::Spot;
            break;
        case cgltf_light_type_point:
        case cgltf_light_type_invalid:
        case cgltf_light_type_max_enum:
            light.type = LightType::Point;
            break;
    }
    std::copy_n(source.color, light.color.size(), light.color.begin());
    light.intensity = source.intensity;
    light.range = source.range;
    light.innerConeAngle = source.spot_inner_cone_angle;
    light.outerConeAngle = source.spot_outer_cone_angle;
    light.castsShadow = source.extras.data != nullptr && extrasFlag(source.extras.data, "castsShadow");
    return light;
}

// The nodes of the scene shown by default (or of the first scene, or every node without a parent when the
// file has no scene), depth first: every parent comes before its children, which keep their order.
void appendNodes(const cgltf_data& data, std::vector<Node>& nodes)
{
    std::vector<const cgltf_node*> roots;
    const cgltf_scene* const scene =
        data.scene != nullptr ? data.scene : (data.scenes_count > 0 ? &data.scenes[0] : nullptr);
    if (scene != nullptr)
    {
        roots.assign(scene->nodes, scene->nodes + scene->nodes_count);
    }
    else
    {
        for (cgltf_size i = 0; i < data.nodes_count; ++i)
        {
            if (data.nodes[i].parent == nullptr)
            {
                roots.push_back(&data.nodes[i]);
            }
        }
    }

    // cgltf rejects a node with two parents and a scene root with a parent: the nodes form trees, and the
    // walk visits each node once.
    struct Pending
    {
        const cgltf_node* node;
        u32 parent;
    };
    std::vector<Pending> stack;
    for (auto root = roots.rbegin(); root != roots.rend(); ++root)
    {
        stack.push_back({*root, kNoIndex});
    }
    while (!stack.empty())
    {
        const Pending pending = stack.back();
        stack.pop_back();
        const cgltf_node& source = *pending.node;
        Node node;
        node.name = nameOr(source.name, "node", cgltf_node_index(&data, &source));
        node.parent = pending.parent;
        cgltf_node_transform_local(&source, node.localTransform.data());
        cgltf_node_transform_world(&source, node.worldTransform.data());
        if (source.mesh != nullptr)
        {
            node.mesh = static_cast<u32>(cgltf_mesh_index(&data, source.mesh));
        }
        if (source.light != nullptr)
        {
            node.light = static_cast<u32>(cgltf_light_index(&data, source.light));
        }
        if (source.has_mesh_gpu_instancing)
        {
            logWarn("Node '{}': its instances (EXT_mesh_gpu_instancing) are ignored: the mesh is placed once",
                    node.name);
        }
        const auto index = static_cast<u32>(nodes.size());
        nodes.push_back(std::move(node));
        for (cgltf_size child = source.children_count; child > 0; --child)
        {
            stack.push_back({source.children[child - 1], index});
        }
    }
}

} // namespace

void computeBounds(SceneMesh& mesh)
{
    mesh.bounds = {};
    for (MeshPart& part : mesh.parts)
    {
        KAY_ASSERT_MSG(usize{part.firstIndex} + part.indexCount <= mesh.indices.size(),
                       "computeBounds: the part has indices past the end of the mesh's");
        part.bounds = {};
        for (const u32 index : std::span(mesh.indices).subspan(part.firstIndex, part.indexCount))
        {
            KAY_ASSERT_MSG(index < mesh.vertices.size(), "computeBounds: an index is past the last vertex");
            const std::array<f32, 3>& position = mesh.vertices[index].position;
            part.bounds.expand(math::Vec3(position[0], position[1], position[2]));
        }
        mesh.bounds.merge(part.bounds);
    }
}

u64 systemMemoryBytes(const SceneAsset& asset)
{
    u64 bytes = heapBytes(asset.nodes) + heapBytes(asset.meshes) + heapBytes(asset.materials) +
                heapBytes(asset.images) + heapBytes(asset.lights);
    for (const Node& node : asset.nodes)
    {
        bytes += heapBytes(node.name);
    }
    for (const SceneMesh& mesh : asset.meshes)
    {
        bytes +=
            heapBytes(mesh.name) + heapBytes(mesh.vertices) + heapBytes(mesh.indices) + heapBytes(mesh.parts);
    }
    for (const Material& material : asset.materials)
    {
        bytes += heapBytes(material.name);
    }
    for (const SceneImage& image : asset.images)
    {
        bytes += heapBytes(image.name) + heapBytes(image.image.levels) + heapBytes(image.image.pixels);
    }
    for (const Light& light : asset.lights)
    {
        bytes += heapBytes(light.name);
    }
    return bytes;
}

std::optional<SceneAsset> loadGltf(const std::filesystem::path& path, JobSystem* jobs)
{
    KAY_PROFILE_ZONE("Load glTF");
    const Stopwatch stopwatch;
    const std::string pathText = toUtf8String(path);
    cgltf_options options{};
    options.file.read = &readFile;
    options.file.release = &releaseFile;

    cgltf_data* parsed = nullptr;
    const cgltf_result parseResult = cgltf_parse_file(&options, pathText.c_str(), &parsed);
    if (parseResult != cgltf_result_success)
    {
        logError("Cannot load {}: {}", pathText, describe(parseResult));
        return std::nullopt;
    }
    const DataPointer data(parsed);
    if (!checkRequiredExtensions(*data, pathText))
    {
        return std::nullopt;
    }
    const cgltf_result buffersResult = cgltf_load_buffers(&options, data.get(), pathText.c_str());
    if (buffersResult != cgltf_result_success)
    {
        logError("Cannot load the buffers of {}: {}", pathText, describe(buffersResult));
        return std::nullopt;
    }
    const cgltf_result validation = cgltf_validate(data.get());
    if (validation != cgltf_result_success)
    {
        logError("Cannot load {}: it is not valid glTF 2.0 ({})", pathText, describe(validation));
        return std::nullopt;
    }

    // Materials first: they ask for the images, which are decoded, all together, before the meshes, which
    // look at their normal maps. Meshes, materials and lights keep the order of the file, so the indices of
    // glTF stay valid.
    SceneAsset asset;
    ImageLoader images(*data, path.parent_path());
    asset.materials.reserve(data->materials_count);
    for (cgltf_size i = 0; i < data->materials_count; ++i)
    {
        asset.materials.push_back(
            convertMaterial(data->materials[i], nameOr(data->materials[i].name, "material", i), images));
    }
    const std::vector<u32> imageIndices = images.decode(jobs, asset.images);
    for (Material& material : asset.materials)
    {
        resolveTextures(material, imageIndices);
    }
    usize triangles = 0;
    asset.meshes.reserve(data->meshes_count);
    for (cgltf_size i = 0; i < data->meshes_count; ++i)
    {
        const cgltf_mesh& source = data->meshes[i];
        SceneMesh mesh;
        mesh.name = nameOr(source.name, "mesh", i);
        for (cgltf_size primitive = 0; primitive < source.primitives_count; ++primitive)
        {
            appendPrimitive(*data, source.primitives[primitive], primitive, asset.materials, mesh);
        }
        computeBounds(mesh);
        triangles += mesh.indices.size() / 3;
        asset.meshes.push_back(std::move(mesh));
    }
    asset.lights.reserve(data->lights_count);
    for (cgltf_size i = 0; i < data->lights_count; ++i)
    {
        asset.lights.push_back(convertLight(data->lights[i], nameOr(data->lights[i].name, "light", i)));
    }
    appendNodes(*data, asset.nodes);

    if (data->animations_count > 0 || data->skins_count > 0 || data->cameras_count > 0)
    {
        logDebug("{}: {} animations, {} skins and {} cameras are not read", pathText, data->animations_count,
                 data->skins_count, data->cameras_count);
    }
    logInfo("Loaded {} in {:.1f} ms: {} nodes, {} meshes ({} triangles), {} materials, {} images, {} lights",
            pathText, stopwatch.elapsedMilliseconds(), asset.nodes.size(), asset.meshes.size(), triangles,
            asset.materials.size(), asset.images.size(), asset.lights.size());
    return asset;
}

} // namespace kay::assets
