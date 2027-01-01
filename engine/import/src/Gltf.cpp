// SPDX-License-Identifier: MIT
// loadGltf: a glTF 2.0 file, parsed by cgltf (Cgltf.h), turned into a SceneAsset.
#include "kay/import/Gltf.h"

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

#include "Cells.h"
#include "Cgltf.h"
#include "CollisionNodes.h"
#include "kay/assets/Image.h"
#include "kay/assets/Mesh.h"
#include "kay/assets/SceneAsset.h"
#include "kay/core/File.h"
#include "kay/core/JobSystem.h"
#include "kay/core/Log.h"
#include "kay/core/Profile.h"
#include "kay/core/Time.h"
#include "kay/core/Types.h"
#include "kay/import/ImageFile.h"
#include "kay/math/Math.h"
#include "kay/math/Pose.h"

namespace kay::import
{
namespace
{

using assets::AlphaMode;
using assets::ColorSpace;
using assets::Image;
using assets::kNoIndex;
using assets::Light;
using assets::LightType;
using assets::Material;
using assets::MeshPart;
using assets::MeshVertex;
using assets::Node;
using assets::SceneAsset;
using assets::SceneImage;
using assets::SceneMesh;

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

[[nodiscard]] bool isDataUri(const char* uri)
{
    return std::string_view(uri).starts_with("data:");
}

// The path of a URI relative to the folder of the .gltf, with its %-escapes, such as %20 for a space, read.
[[nodiscard]] std::filesystem::path pathFromUri(const char* uri)
{
    std::string relative = decodeString(uri);
    relative.resize(cgltf_decode_uri(relative.data()));
    return pathFromUtf8(relative.c_str());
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

    // The request number of the image of `view`, for `use`: the same for every use of that image in the same
    // color space; kNoIndex when the view has no texture or its image cannot be used. `material` and `slot`
    // name the use in the log.
    [[nodiscard]] u32 texture(const cgltf_texture_view& view, TextureUse use, std::string_view material,
                              std::string_view slot, f32 alphaCutoff = 0.0f)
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
            m_requested.try_emplace({imageIndex, colorSpaceOf(use)}, static_cast<u32>(m_requests.size()));
        if (firstUse)
        {
            m_requests.push_back(Request{texture.image, use, alphaCutoff,
                                         imageName(*texture.image, imageIndex), std::string(material),
                                         std::string(slot)});
            return entry->second;
        }
        Request& request = m_requests[entry->second];
        if (request.use != use)
        {
            // Two uses in the same color space: the one that keeps what both need.
            request.use =
                colorSpaceOf(use) == ColorSpace::Srgb ? TextureUse::ColorAndAlpha : TextureUse::Data;
        }
        request.alphaCutoff = std::max(request.alphaCutoff, alphaCutoff);
        return entry->second;
    }

    // Whether the image of `view` has a pixel with an alpha below 1. False without an image, or with one that
    // cannot be read.
    [[nodiscard]] bool hasTransparency(const cgltf_texture_view& view) const
    {
        if (view.texture == nullptr || view.texture->image == nullptr)
        {
            return false;
        }
        Request request;
        request.image = view.texture->image;
        request.name = imageName(*request.image, cgltf_image_index(&m_data, request.image));
        std::vector<std::byte> storage;
        const std::optional<std::span<const std::byte>> file = read(request, storage);
        return file && import::hasTransparency(*file, request.name);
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
                std::vector<std::byte> storage;
                const std::optional<std::span<const std::byte>> file = read(m_requests[i], storage);
                if (file)
                {
                    assets::ImageLoadOptions options;
                    options.colorSpace = colorSpaceOf(m_requests[i].use);
                    decoded[i] = decodeImage(*file, m_requests[i].name, options);
                }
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
        return collect(decoded, [&images](const Request& request, Image& image)
                       { images.push_back(SceneImage{request.name, std::move(image)}); });
    }

    // Like decode, but the images stay as the file has them, PNG or JPEG.
    [[nodiscard]] std::vector<u32> copy(std::vector<EncodedImage>& images) const
    {
        std::vector<std::optional<std::vector<std::byte>>> files(m_requests.size());
        for (usize i = 0; i < m_requests.size(); ++i)
        {
            std::vector<std::byte> storage;
            const std::optional<std::span<const std::byte>> file = read(m_requests[i], storage);
            if (file)
            {
                files[i] =
                    storage.empty() ? std::vector<std::byte>(file->begin(), file->end()) : std::move(storage);
            }
        }
        return collect(files,
                       [&images](const Request& request, std::vector<std::byte>& bytes)
                       {
                           images.push_back(EncodedImage{request.name, request.use, request.alphaCutoff,
                                                         std::move(bytes)});
                       });
    }

    // How many images were asked for.
    [[nodiscard]] usize requestCount() const { return m_requests.size(); }

private:
    // An image to load, with the first use that asked for it, for the log.
    struct Request
    {
        const cgltf_image* image = nullptr;
        TextureUse use = TextureUse::Color;
        f32 alphaCutoff = 0.0f;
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
        if (image.uri != nullptr && !isDataUri(image.uri))
        {
            return toUtf8String(pathFromUtf8(decodeString(image.uri).c_str()).filename());
        }
        return std::format("image {}", index);
    }

    // Numbers the images that were loaded and gives each to `add`; the others are logged and have kNoIndex.
    template <typename Loaded, typename Add>
    [[nodiscard]] std::vector<u32> collect(std::vector<std::optional<Loaded>>& loaded, const Add& add) const
    {
        std::vector<u32> indices(m_requests.size(), kNoIndex);
        u32 next = 0;
        for (usize i = 0; i < m_requests.size(); ++i)
        {
            const Request& request = m_requests[i];
            if (!loaded[i].has_value())
            {
                logError("Material '{}': its {} texture, image '{}', is left out", request.material,
                         request.slot, request.name);
                continue;
            }
            indices[i] = next++;
            add(request, *loaded[i]);
        }
        return indices;
    }

    // The PNG or JPEG file of an image: inside the .glb, or read into `storage`. nullopt, logged, when it
    // cannot be read. Safe on several threads at once: it only reads the parsed file.
    [[nodiscard]] std::optional<std::span<const std::byte>> read(const Request& request,
                                                                 std::vector<std::byte>& storage) const
    {
        const cgltf_image& image = *request.image;
        if (image.buffer_view != nullptr)
        {
            // Inside a .glb: the PNG or JPEG file is in the binary buffer.
            const u8* const bytes = cgltf_buffer_view_data(image.buffer_view);
            if (bytes == nullptr)
            {
                logError("Image '{}': its buffer view has no data", request.name);
                return std::nullopt;
            }
            return std::as_bytes(std::span(bytes, image.buffer_view->size));
        }
        if (image.uri == nullptr)
        {
            logError("Image '{}' has neither a file nor a buffer view", request.name);
            return std::nullopt;
        }
        if (isDataUri(image.uri))
        {
            logError("Image '{}' is embedded in the .gltf as a data URI, which is not read: keep images in "
                     "separate files, or use a .glb",
                     request.name);
            return std::nullopt;
        }
        std::optional<std::vector<std::byte>> file = readBinaryFile(m_folder / pathFromUri(image.uri));
        if (!file)
        {
            return std::nullopt; // readBinaryFile has logged why
        }
        storage = std::move(*file);
        return storage;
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
    // Many exporters write BLEND for whatever is connected to an alpha: when nothing of the material lets one
    // see through, it is opaque, which costs much less to draw.
    const bool blended =
        source.alpha_mode == cgltf_alpha_mode_blend &&
        (material.baseColorFactor[3] < 1.0f || images.hasTransparency(pbr.base_color_texture));
    const bool masked = source.alpha_mode == cgltf_alpha_mode_mask;
    material.alphaMode = blended ? AlphaMode::Blend : (masked ? AlphaMode::Mask : AlphaMode::Opaque);
    if (source.has_pbr_metallic_roughness)
    {
        // The shader compares the cutoff with the alpha of the texture times that of the factor.
        const f32 cutoff = masked && material.baseColorFactor[3] > 0.0f
                               ? std::min(source.alpha_cutoff / material.baseColorFactor[3], 1.0f)
                               : 0.0f;
        material.baseColorTexture = images.texture(
            pbr.base_color_texture,
            material.alphaMode == AlphaMode::Opaque ? TextureUse::Color : TextureUse::ColorAndAlpha,
            material.name, "base color", cutoff);
        material.metallicRoughnessTexture = images.texture(pbr.metallic_roughness_texture, TextureUse::Data,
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
        images.texture(source.normal_texture, TextureUse::Normals, material.name, "normal");
    material.normalScale = source.normal_texture.texture != nullptr ? source.normal_texture.scale : 1.0f;
    material.occlusionTexture =
        images.texture(source.occlusion_texture, TextureUse::Mask, material.name, "occlusion");
    material.occlusionStrength =
        source.occlusion_texture.texture != nullptr ? source.occlusion_texture.scale : 1.0f;
    std::copy_n(source.emissive_factor, material.emissiveFactor.size(), material.emissiveFactor.begin());
    material.emissiveStrength =
        source.has_emissive_strength ? source.emissive_strength.emissive_strength : 1.0f;
    material.emissiveTexture =
        images.texture(source.emissive_texture, TextureUse::Color, material.name, "emissive");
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
                               std::string_view attributeName, cgltf_int set = 0) -> const cgltf_accessor*
    {
        const cgltf_accessor* const accessor = cgltf_find_accessor(&primitive, type, set);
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
    const cgltf_accessor* const secondUvs = attribute(cgltf_attribute_type_texcoord, 2, "second uvs", 1);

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
    const std::vector<f32> secondUvValues =
        secondUvs != nullptr ? readFloats(*secondUvs) : std::vector<f32>{};
    if (positionValues.size() != vertexCount * 3 ||
        (normals != nullptr && normalValues.size() != vertexCount * 3) ||
        (tangents != nullptr && tangentValues.size() != vertexCount * 4) ||
        (uvs != nullptr && uvValues.size() != vertexCount * 2) ||
        (secondUvs != nullptr && secondUvValues.size() != vertexCount * 2))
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
    // To be called with the vertices: appendMesh drops the list when it is not as long as theirs.
    const auto addSecondUv = [&](usize i)
    {
        if (secondUvs != nullptr)
        {
            mesh.secondUvs.push_back({secondUvValues[i * 2], secondUvValues[i * 2 + 1]});
        }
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
            addSecondUv(i);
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
            for (usize corner = 0; corner < 3; ++corner)
            {
                addSecondUv(indices[first + corner]);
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

// The local transform of a node, in its parts.
[[nodiscard]] math::Pose nodePose(const cgltf_node& node)
{
    if (node.has_matrix)
    {
        std::array<f32, 16> matrix{};
        std::copy_n(node.matrix, matrix.size(), matrix.begin());
        return math::poseFromMatrix(math::matrixFromColumns(matrix));
    }
    math::Pose pose;
    pose.position = {node.translation[0], node.translation[1], node.translation[2]};
    pose.rotation = math::Quat(node.rotation[3], node.rotation[0], node.rotation[1], node.rotation[2]);
    pose.scale = {node.scale[0], node.scale[1], node.scale[2]};
    return pose;
}

// The nodes of the scene shown by default (or of the first scene, or every node without a parent when the
// file has no scene), depth first: every parent comes before its children, which keep their order.
// `poses` gets the local transform of each.
void appendNodes(const cgltf_data& data, std::vector<Node>& nodes, std::vector<math::Pose>& poses)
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
        poses.push_back(nodePose(source));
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

// Reads the .gltf or .glb in `path` with its buffers, and checks it; nullptr, after logging why, when it
// cannot be loaded.
[[nodiscard]] DataPointer parse(const std::filesystem::path& path)
{
    const std::string pathText = toUtf8String(path);
    cgltf_options options{};
    options.file.read = &readFile;
    options.file.release = &releaseFile;

    cgltf_data* parsed = nullptr;
    const cgltf_result parseResult = cgltf_parse_file(&options, pathText.c_str(), &parsed);
    if (parseResult != cgltf_result_success)
    {
        logError("Cannot load {}: {}", pathText, describe(parseResult));
        return nullptr;
    }
    DataPointer data(parsed);
    if (!checkRequiredExtensions(*data, pathText))
    {
        return nullptr;
    }
    const cgltf_result buffersResult = cgltf_load_buffers(&options, data.get(), pathText.c_str());
    if (buffersResult != cgltf_result_success)
    {
        logError("Cannot load the buffers of {}: {}", pathText, describe(buffersResult));
        return nullptr;
    }
    const cgltf_result validation = cgltf_validate(data.get());
    if (validation != cgltf_result_success)
    {
        logError("Cannot load {}: it is not valid glTF 2.0 ({})", pathText, describe(validation));
        return nullptr;
    }
    return data;
}

// Everything of the file but its images. Materials first: they ask `images` for their textures, and
// `loadImages` loads them, all together, before the meshes, which look at their normal maps; it gives the
// index of each request. Meshes, materials and lights keep the order of the file, so the indices of glTF stay
// valid.
template <typename LoadImages>
void convert(const cgltf_data& data, ImageLoader& images, const LoadImages& loadImages, SceneAsset& asset,
             std::vector<math::Pose>& poses)
{
    asset.materials.reserve(data.materials_count);
    std::string opaque; // the materials that are transparent in name only
    for (cgltf_size i = 0; i < data.materials_count; ++i)
    {
        const cgltf_material& source = data.materials[i];
        const Material& material =
            asset.materials.emplace_back(convertMaterial(source, nameOr(source.name, "material", i), images));
        if (source.alpha_mode == cgltf_alpha_mode_blend && material.alphaMode == AlphaMode::Opaque)
        {
            opaque += std::format("{}'{}'", opaque.empty() ? "" : ", ", material.name);
        }
    }
    if (!opaque.empty())
    {
        logInfo("Materials with alpha mode BLEND whose alpha is 1 everywhere, read as opaque: {}", opaque);
    }
    const std::vector<u32> imageIndices = loadImages();
    for (Material& material : asset.materials)
    {
        resolveTextures(material, imageIndices);
    }
    asset.meshes.reserve(data.meshes_count);
    for (cgltf_size i = 0; i < data.meshes_count; ++i)
    {
        const cgltf_mesh& source = data.meshes[i];
        SceneMesh mesh;
        mesh.name = nameOr(source.name, "mesh", i);
        for (cgltf_size primitive = 0; primitive < source.primitives_count; ++primitive)
        {
            appendPrimitive(data, source.primitives[primitive], primitive, asset.materials, mesh);
        }
        if (mesh.secondUvs.size() != mesh.vertices.size())
        {
            mesh.secondUvs.clear(); // a part has none: they are of no use to the others
        }
        assets::computeBounds(mesh);
        asset.meshes.push_back(std::move(mesh));
    }
    asset.lights.reserve(data.lights_count);
    for (cgltf_size i = 0; i < data.lights_count; ++i)
    {
        asset.lights.push_back(convertLight(data.lights[i], nameOr(data.lights[i].name, "light", i)));
    }
    appendNodes(data, asset.nodes, poses);
}

} // namespace

std::optional<assets::SceneAsset> loadGltf(const std::filesystem::path& path, JobSystem* jobs)
{
    KAY_PROFILE_ZONE("Load glTF");
    const Stopwatch stopwatch;
    const DataPointer data = parse(path);
    if (data == nullptr)
    {
        return std::nullopt; // parse has logged why
    }
    SceneAsset asset;
    ImageLoader images(*data, path.parent_path());
    std::vector<math::Pose> poses; // nobody asks for them here
    convert(*data, images, [&] { return images.decode(jobs, asset.images); }, asset, poses);
    const std::string pathText = toUtf8String(path);
    if (!extractCells(asset, pathText) || !extractCollision(asset, pathText))
    {
        return std::nullopt; // logged
    }

    if (data->animations_count > 0 || data->skins_count > 0 || data->cameras_count > 0)
    {
        logDebug("{}: {} animations, {} skins and {} cameras are not read", pathText, data->animations_count,
                 data->skins_count, data->cameras_count);
    }
    usize triangles = 0;
    for (const SceneMesh& mesh : asset.meshes)
    {
        triangles += mesh.indices.size() / 3;
    }
    logInfo("Loaded {} in {:.1f} ms: {} nodes, {} meshes ({} triangles), {} materials, {} images, {} lights",
            pathText, stopwatch.elapsedMilliseconds(), asset.nodes.size(), asset.meshes.size(), triangles,
            asset.materials.size(), asset.images.size(), asset.lights.size());
    return asset;
}

std::optional<GltfFile> readGltf(const std::filesystem::path& path)
{
    KAY_PROFILE_ZONE("Read glTF");
    const DataPointer data = parse(path);
    if (data == nullptr)
    {
        return std::nullopt; // parse has logged why
    }
    GltfFile file;
    ImageLoader images(*data, path.parent_path());
    convert(*data, images, [&] { return images.copy(file.images); }, file.asset, file.poses);
    const std::string pathText = toUtf8String(path);
    if (!extractCells(file.asset, pathText) || !extractCollision(file.asset, pathText))
    {
        return std::nullopt; // logged
    }
    file.complete = file.images.size() == images.requestCount();
    for (const EncodedImage& image : file.images)
    {
        file.asset.images.emplace_back().name = image.name;
    }

    const auto addDependency = [&file](const char* uri)
    {
        if (uri != nullptr && !isDataUri(uri))
        {
            std::filesystem::path dependency = pathFromUri(uri).lexically_normal();
            if (std::ranges::find(file.dependencies, dependency) == file.dependencies.end())
            {
                file.dependencies.push_back(std::move(dependency));
            }
        }
    };
    for (cgltf_size i = 0; i < data->buffers_count; ++i)
    {
        addDependency(data->buffers[i].uri);
    }
    for (cgltf_size i = 0; i < data->images_count; ++i)
    {
        addDependency(data->images[i].uri);
    }
    return file;
}

} // namespace kay::import
