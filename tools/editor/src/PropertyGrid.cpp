// SPDX-License-Identifier: MIT
#include "PropertyGrid.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <utility>

#include <imgui.h>

namespace kay::editor
{
namespace
{

constexpr f32 kLabelWidth = 0.4f; // of the window
// A range that is wider than this gets a slider that is finer near 0: a mass goes from grams to tons.
constexpr f64 kWideRange = 1000.0;
constexpr f32 kDragSpeed = 0.01f;         // of the value, for each pixel
constexpr f32 kSmallestDragSpeed = 0.01f; // in the unit of the field
constexpr usize kTextCapacity = 256;

[[nodiscard]] f32 encodeSrgb(f32 linear)
{
    return linear <= 0.0031308f ? 12.92f * linear : 1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f;
}

[[nodiscard]] f32 decodeSrgb(f32 encoded)
{
    return encoded <= 0.04045f ? encoded / 12.92f : std::pow((encoded + 0.055f) / 1.055f, 2.4f);
}

// "%.3f m": what ImGui prints a number with. A '%' in the unit would be a format.
[[nodiscard]] std::string numberFormat(std::string_view unit, std::string_view digits = "%.3f")
{
    std::string format(digits);
    if (!unit.empty())
    {
        format += ' ';
        for (const char character : unit)
        {
            format += character == '%' ? "%%" : std::string(1, character);
        }
    }
    return format;
}

[[nodiscard]] f32 dragSpeed(f32 value)
{
    return std::max(std::abs(value) * kDragSpeed, kSmallestDragSpeed);
}

// A step of a value that the mouse is dragging, and not one that has been typed.
[[nodiscard]] bool isDragging()
{
    return ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left);
}

} // namespace

std::string labelOf(std::string_view fieldName)
{
    std::string label;
    for (const char character : fieldName)
    {
        const bool upper = character >= 'A' && character <= 'Z';
        if (label.empty())
        {
            label +=
                character >= 'a' && character <= 'z' ? static_cast<char>(character - 'a' + 'A') : character;
        }
        else if (upper)
        {
            label += ' ';
            label += static_cast<char>(character - 'A' + 'a');
        }
        else
        {
            label += character;
        }
    }
    return label;
}

std::optional<PropertyEdit> PropertyGrid::draw(const TypeInfo& type, void* object, const Options& options)
{
    m_options = &options;
    m_edit.reset();
    drawFields(type, object, {});
    m_options = nullptr;
    return std::exchange(m_edit, std::nullopt);
}

void PropertyGrid::changed(const std::string& path, bool continuous)
{
    m_edit = PropertyEdit{path, continuous};
}

void PropertyGrid::drawFields(const TypeInfo& type, void* object, const std::string& path)
{
    for (const FieldInfo& field : type.fields)
    {
        const std::string fieldPath =
            path.empty() ? std::string(field.name) : std::format("{}.{}", path, field.name);
        const bool hidden =
            std::ranges::find(m_options->hidden, std::string_view(fieldPath)) != m_options->hidden.end();
        if (!hidden && field.type().kind != TypeKind::List)
        {
            drawField(field, fieldAddress(field, object), fieldPath);
        }
    }
}

void PropertyGrid::drawField(const FieldInfo& field, void* value, const std::string& path)
{
    const TypeInfo& type = field.type();
    ImGui::PushID(path.c_str());
    if (type.kind == TypeKind::Optional)
    {
        drawOptional(type, field, value, path);
    }
    else if (type.kind == TypeKind::Struct)
    {
        if (ImGui::CollapsingHeader(labelOf(field.name).c_str(), ImGuiTreeNodeFlags_DefaultOpen))
        {
            drawFields(type, value, path);
        }
    }
    else
    {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(labelOf(field.name).c_str());
        if (!field.meta.description.empty())
        {
            ImGui::SetItemTooltip("%.*s", static_cast<int>(field.meta.description.size()),
                                  field.meta.description.data());
        }
        ImGui::SameLine(kLabelWidth * ImGui::GetWindowWidth());
        ImGui::SetNextItemWidth(-std::numeric_limits<f32>::min()); // as wide as there is room
        drawValue(type, field, value, path);
    }
    ImGui::PopID();
}

void PropertyGrid::drawValue(const TypeInfo& type, const FieldInfo& field, void* value,
                             const std::string& path)
{
    switch (type.kind)
    {
        case TypeKind::Bool:
            if (ImGui::Checkbox("##value", static_cast<bool*>(value)))
            {
                changed(path, false);
            }
            break;
        case TypeKind::Int:
        case TypeKind::UInt:
            drawInteger(type, field.meta, value, path);
            break;
        case TypeKind::Real:
            drawReal(type, field.meta, value, path);
            break;
        case TypeKind::Enum:
            drawEnum(type, value, path);
            break;
        case TypeKind::Vector:
            drawVector(type, field.meta, value, path);
            break;
        case TypeKind::Quaternion:
            drawRotation(value, path);
            break;
        case TypeKind::String:
            drawText(*static_cast<std::string*>(value), path);
            break;
        case TypeKind::Guid:
        {
            Guid& guid = *static_cast<Guid*>(value);
            if (!m_options->chooseGuid)
            {
                ImGui::TextUnformatted(toString(guid).c_str());
            }
            else if (m_options->chooseGuid(field, guid))
            {
                changed(path, false);
            }
            break;
        }
        case TypeKind::Struct:
        case TypeKind::List:
        case TypeKind::Optional:
            break; // drawField
    }
}

void PropertyGrid::drawInteger(const TypeInfo& type, const FieldMeta& meta, void* value,
                               const std::string& path)
{
    i64 number = integerValue(type, value);
    bool edited = false;
    if (!meta.choices.empty())
    {
        if (ImGui::BeginCombo("##value", std::format("{}", number).c_str()))
        {
            for (const u32 choice : meta.choices)
            {
                if (ImGui::Selectable(std::format("{}", choice).c_str(), number == choice))
                {
                    number = choice;
                    edited = true;
                }
            }
            ImGui::EndCombo();
        }
        if (edited && setIntegerValue(type, value, number))
        {
            changed(path, false);
        }
        return;
    }
    // What the type and the field both hold.
    const u32 bits = 8 * static_cast<u32>(type.size);
    const bool isSigned = type.kind == TypeKind::Int;
    const i64 most = bits == 64 ? std::numeric_limits<i64>::max()
                                : static_cast<i64>((u64{1} << (isSigned ? bits - 1 : bits)) - 1);
    i64 low = isSigned ? -most - 1 : 0;
    i64 high = most;
    if (meta.min > static_cast<f64>(low))
    {
        low = static_cast<i64>(std::ceil(meta.min));
    }
    if (meta.max < static_cast<f64>(high))
    {
        high = static_cast<i64>(std::floor(meta.max));
    }
    const std::string format = numberFormat(meta.unit, "%lld");
    static_assert(sizeof(long long) == sizeof(i64));
    if (std::isfinite(meta.min) && std::isfinite(meta.max))
    {
        edited = ImGui::SliderScalar("##value", ImGuiDataType_S64, &number, &low, &high, format.c_str(),
                                     ImGuiSliderFlags_AlwaysClamp);
    }
    else
    {
        edited = ImGui::DragScalar("##value", ImGuiDataType_S64, &number, 0.1f, &low, &high, format.c_str(),
                                   ImGuiSliderFlags_AlwaysClamp);
    }
    if (edited && setIntegerValue(type, value, std::clamp(number, low, high)))
    {
        changed(path, isDragging());
    }
}

void PropertyGrid::drawReal(const TypeInfo& type, const FieldMeta& meta, void* value, const std::string& path)
{
    // People read degrees.
    const bool isAngle = meta.hint == FieldHint::Angle;
    const f64 scale = isAngle ? 180.0 / static_cast<f64>(math::kPi) : 1.0;
    auto number = static_cast<f32>(realValue(type, value) * scale);
    const auto low = static_cast<f32>(meta.min * scale);
    const auto high = static_cast<f32>(meta.max * scale);
    const std::string format = isAngle ? numberFormat("deg", "%.1f") : numberFormat(meta.unit);
    bool edited = false;
    if (std::isfinite(meta.min) && std::isfinite(meta.max))
    {
        ImGuiSliderFlags flags = ImGuiSliderFlags_AlwaysClamp;
        if (meta.max - meta.min > kWideRange)
        {
            flags |= ImGuiSliderFlags_Logarithmic;
        }
        edited = ImGui::SliderFloat("##value", &number, low, high, format.c_str(), flags);
    }
    else
    {
        // ImGui has no range with one end: the other is the largest number.
        constexpr f32 kMost = std::numeric_limits<f32>::max();
        edited = ImGui::DragFloat("##value", &number, dragSpeed(number), std::max(low, -kMost),
                                  std::min(high, kMost), format.c_str(), ImGuiSliderFlags_AlwaysClamp);
    }
    if (edited && std::isfinite(number))
    {
        // In radians again, the ends would be a little beyond the range.
        setRealValue(type, value, std::clamp(static_cast<f64>(number) / scale, meta.min, meta.max));
        changed(path, isDragging());
    }
}

void PropertyGrid::drawEnum(const TypeInfo& type, void* value, const std::string& path)
{
    const std::string_view current = enumName(type, value);
    if (!ImGui::BeginCombo("##value", labelOf(current).c_str()))
    {
        return;
    }
    for (const EnumValue& choice : type.enumValues)
    {
        if (ImGui::Selectable(labelOf(choice.name).c_str(), choice.name == current) &&
            setEnumName(type, value, choice.name))
        {
            changed(path, false);
        }
    }
    ImGui::EndCombo();
}

void PropertyGrid::drawVector(const TypeInfo& type, const FieldMeta& meta, void* value,
                              const std::string& path)
{
    auto* const components = static_cast<f32*>(value);
    const std::span<f32> all(components, type.componentCount);
    bool edited = false;
    if (meta.hint == FieldHint::Color && type.componentCount >= 3)
    {
        // The widget shows colors as the screen does; the field is linear.
        std::array<f32, 3> shown{encodeSrgb(all[0]), encodeSrgb(all[1]), encodeSrgb(all[2])};
        const std::array<f32, 3> before = shown;
        edited = ImGui::ColorEdit3("##value", shown.data(), ImGuiColorEditFlags_Float);
        for (usize i = 0; edited && i < shown.size(); ++i)
        {
            if (shown[i] != before[i]) // the others keep all their digits
            {
                all[i] = decodeSrgb(std::max(shown[i], 0.0f));
            }
        }
    }
    else
    {
        f32 largest = 0.0f;
        for (const f32 component : all)
        {
            largest = std::max(largest, std::abs(component));
        }
        const std::string format = numberFormat(meta.unit);
        edited = ImGui::DragScalarN("##value", ImGuiDataType_Float, components,
                                    static_cast<int>(type.componentCount), dragSpeed(largest), nullptr,
                                    nullptr, format.c_str());
    }
    if (!edited)
    {
        return;
    }
    for (f32& component : all)
    {
        component = static_cast<f32>(
            std::clamp(static_cast<f64>(std::isfinite(component) ? component : 0.0f), meta.min, meta.max));
    }
    changed(path, ImGui::IsMouseDown(ImGuiMouseButton_Left));
}

void PropertyGrid::drawRotation(void* value, const std::string& path)
{
    auto& rotation = *static_cast<math::Quat*>(value);
    if (path != m_anglesPath || m_anglesRotation != rotation)
    {
        m_anglesPath = path;
        m_anglesRotation = rotation;
        m_angles = glm::eulerAngles(rotation) * math::degrees(1.0f);
    }
    if (ImGui::DragFloat3("##value", &m_angles.x, 0.5f, 0.0f, 0.0f, "%.1f deg") &&
        std::isfinite(m_angles.x) && std::isfinite(m_angles.y) && std::isfinite(m_angles.z))
    {
        rotation = glm::normalize(math::Quat(m_angles * math::radians(1.0f)));
        m_anglesRotation = rotation;
        changed(path, ImGui::IsMouseDown(ImGuiMouseButton_Left));
    }
}

void PropertyGrid::drawText(std::string& text, const std::string& path)
{
    std::array<char, kTextCapacity> buffer{};
    text.copy(buffer.data(), buffer.size() - 1);
    // At each letter, and not at the end: whoever goes elsewhere without pressing Enter loses nothing. Esc
    // gives back the text of the beginning.
    if (ImGui::InputText("##value", buffer.data(), buffer.size()))
    {
        text = buffer.data();
        changed(path, true);
    }
}

void PropertyGrid::drawOptional(const TypeInfo& type, const FieldInfo& field, void* optional,
                                const std::string& path)
{
    bool present = listSize(type, optional) != 0;
    const std::string label = labelOf(field.name);
    ImGui::SeparatorText(label.c_str());
    if (ImGui::Checkbox(std::format("Has a {}", field.name).c_str(), &present))
    {
        type.list->resize(optional, present ? 1 : 0);
        changed(path, false);
    }
    if (!field.meta.description.empty())
    {
        ImGui::SetItemTooltip("%.*s", static_cast<int>(field.meta.description.size()),
                              field.meta.description.data());
    }
    if (!present)
    {
        return;
    }
    const TypeInfo& element = type.element();
    void* const value = listElement(type, optional, 0);
    if (element.kind == TypeKind::Struct)
    {
        drawFields(element, value, path);
    }
    else
    {
        ImGui::SetNextItemWidth(-std::numeric_limits<f32>::min());
        drawValue(element, field, value, path);
    }
}

} // namespace kay::editor
