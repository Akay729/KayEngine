// SPDX-License-Identifier: MIT
// saveLights writes its JSON by itself: cgltf_write, the writer that comes with cgltf, copies the names as
// they are, quotes included, and gives every number nine digits.
#include "kay/import/LightsFile.h"

#include <array>
#include <cmath>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "kay/core/File.h"
#include "kay/core/Log.h"
#include "kay/core/Types.h"

namespace kay::import
{
namespace
{

// `text` as a JSON string, quotes included. What is not ASCII stays as it is: JSON is UTF-8.
[[nodiscard]] std::string jsonString(std::string_view text)
{
    std::string json = "\"";
    for (const char character : text)
    {
        if (character == '"' || character == '\\')
        {
            json += '\\';
            json += character;
        }
        else if (static_cast<unsigned char>(character) < 0x20)
        {
            std::format_to(std::back_inserter(json), "\\u{:04x}", static_cast<u32>(character));
        }
        else
        {
            json += character;
        }
    }
    json += '"';
    return json;
}

// Finite numbers as a JSON array, each with the fewest digits that read back as the same f32.
template <typename Number, usize N>
[[nodiscard]] std::string jsonArray(const std::array<Number, N>& values)
{
    std::string json = "[";
    for (usize i = 0; i < N; ++i)
    {
        std::format_to(std::back_inserter(json), "{}{}", i > 0 ? ", " : "", values[i]);
    }
    json += ']';
    return json;
}

// The name of the type in KHR_lights_punctual.
[[nodiscard]] std::string_view typeName(assets::LightType type)
{
    switch (type)
    {
        case assets::LightType::Directional:
            return "directional";
        case assets::LightType::Point:
            return "point";
        case assets::LightType::Spot:
            return "spot";
    }
    return "point";
}

// `value` with six decimals, enough to point a light within a thousandth of a millimeter at one meter. A
// light that is read and saved again without being turned finds its numbers as they were, not changed in the
// last digit.
[[nodiscard]] f32 sixDecimals(f64 value)
{
    return static_cast<f32>(std::round(value * 1e6) / 1e6);
}

// The quaternion (x, y, z, w) of the shortest rotation that turns -Z, along which a glTF light shines, into
// `direction`; nullopt for a direction of length 0 or not finite.
[[nodiscard]] std::optional<std::array<f32, 4>> rotationTo(const std::array<f32, 3>& direction)
{
    f64 x = direction[0];
    f64 y = direction[1];
    f64 z = direction[2];
    const f64 length = std::hypot(x, y, z);
    if (!(length > 0.0) || !std::isfinite(length))
    {
        return std::nullopt;
    }
    x /= length;
    y /= length;
    z /= length;
    // The axis is the cross product of -Z and the direction, (y, -x, 0), and w is 1 plus their dot product,
    // 1 - z: near +Z, where it is the difference of two numbers close to each other, it is computed from x
    // and y instead.
    const f64 w = z > 0.0 ? (x * x + y * y) / (1.0 + z) : 1.0 - z;
    const f64 norm = std::hypot(x, y, w);
    if (norm == 0.0)
    {
        return std::array<f32, 4>{0.0f, 1.0f, 0.0f, 0.0f}; // +Z: half a turn around Y
    }
    return std::array<f32, 4>{sixDecimals(y / norm), sixDecimals(-x / norm), 0.0f, sixDecimals(w / norm)};
}

[[nodiscard]] bool isFinite(const PlacedLight& placed)
{
    const assets::Light& light = placed.light;
    bool finite = std::isfinite(light.intensity) && std::isfinite(light.range) &&
                  std::isfinite(light.innerConeAngle) && std::isfinite(light.outerConeAngle);
    for (usize i = 0; i < 3; ++i)
    {
        finite = finite && std::isfinite(light.color[i]) && std::isfinite(placed.position[i]);
    }
    return finite;
}

} // namespace

bool saveLights(std::span<const PlacedLight> lights, const std::filesystem::path& path)
{
    const std::string pathText = toUtf8String(path);
    std::string sceneNodes; // the indices of the nodes: 0, 1, 2, ...
    std::string nodes;      // one line for each node
    std::string punctual;   // and one for each light
    for (usize i = 0; i < lights.size(); ++i)
    {
        const assets::Light& light = lights[i].light;
        const std::optional<std::array<f32, 4>> rotation = rotationTo(lights[i].direction);
        if (!isFinite(lights[i]) || (light.type != assets::LightType::Point && !rotation.has_value()))
        {
            logError("Cannot save {}: a value of the light '{}' is not a number, or it has no direction",
                     pathText, light.name);
            return false;
        }
        const std::string name = jsonString(light.name);
        const std::string_view separator = i > 0 ? "," : "";

        std::format_to(std::back_inserter(sceneNodes), "{}{}", i > 0 ? ", " : "", i);
        std::format_to(std::back_inserter(nodes), "{}\n    {{\"name\": {}, \"translation\": {}", separator,
                       name, jsonArray(lights[i].position));
        if (light.type != assets::LightType::Point)
        {
            std::format_to(std::back_inserter(nodes), ", \"rotation\": {}", jsonArray(*rotation));
        }
        std::format_to(std::back_inserter(nodes),
                       ", \"extensions\": {{\"KHR_lights_punctual\": {{\"light\": {}}}}}}}", i);

        std::format_to(std::back_inserter(punctual),
                       "{}\n        {{\"name\": {}, \"type\": \"{}\", \"color\": {}, \"intensity\": {}",
                       separator, name, typeName(light.type), jsonArray(light.color), light.intensity);
        if (light.range > 0.0f)
        {
            std::format_to(std::back_inserter(punctual), ", \"range\": {}", light.range);
        }
        if (light.type == assets::LightType::Spot)
        {
            std::format_to(std::back_inserter(punctual),
                           ", \"spot\": {{\"innerConeAngle\": {}, \"outerConeAngle\": {}}}",
                           light.innerConeAngle, light.outerConeAngle);
        }
        if (light.castsShadow)
        {
            punctual += ", \"extras\": {\"castsShadow\": true}";
        }
        punctual += '}';
    }

    std::string json =
        "{\n  \"asset\": {\"version\": \"2.0\", \"generator\": \"KayEngine\"},\n  \"scene\": 0,\n";
    if (lights.empty())
    {
        // glTF has no empty lists: without lights the file has an empty scene.
        json += "  \"scenes\": [{}]\n}\n";
    }
    else
    {
        std::format_to(std::back_inserter(json),
                       "  \"scenes\": [{{\"nodes\": [{}]}}],\n"
                       "  \"nodes\": [{}\n  ],\n"
                       "  \"extensionsUsed\": [\"KHR_lights_punctual\"],\n"
                       "  \"extensions\": {{\n"
                       "    \"KHR_lights_punctual\": {{\n"
                       "      \"lights\": [{}\n      ]\n"
                       "    }}\n"
                       "  }}\n"
                       "}}\n",
                       sceneNodes, nodes, punctual);
    }
    if (!replaceBinaryFile(path, std::as_bytes(std::span(json))))
    {
        return false; // replaceBinaryFile has logged why
    }
    logInfo("Saved {} lights into {}", lights.size(), pathText);
    return true;
}

} // namespace kay::import
