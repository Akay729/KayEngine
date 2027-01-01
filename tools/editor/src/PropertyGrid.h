// SPDX-License-Identifier: MIT
#pragma once

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "kay/core/Guid.h"
#include "kay/core/Reflection.h"
#include "kay/core/Types.h"
#include "kay/math/Math.h"

namespace kay::editor
{

// A field that the user has just changed.
struct PropertyEdit
{
    std::string path;        // "light.intensity"
    bool continuous = false; // a step of a value that is being dragged, or written: others will follow
};

// The widgets of the fields of an object that has a description (kay/core/Reflection.h), one below the other,
// in the ImGui window that is being drawn: a slider for a number with a range, a list for an enum, the
// colors for a color, degrees for an angle. It knows nothing of the object but its description, which gives
// the names, the ranges, the units and the tooltips. A list (TypeKind::List) is not shown.
class PropertyGrid
{
public:
    struct Options
    {
        // The paths of the fields that are not shown.
        std::span<const std::string_view> hidden;
        // Lets the user choose a Guid, whose name only the program knows, with a widget of its own. True when
        // it has changed. Without it a Guid is only shown.
        std::function<bool(const FieldInfo& field, Guid& guid)> chooseGuid;
    };

    // `object` is of `type`, a struct. What the user changes goes into it at once, always within the range of
    // the field. nullopt when nothing has changed in this frame.
    [[nodiscard]] std::optional<PropertyEdit> draw(const TypeInfo& type, void* object,
                                                   const Options& options);

private:
    void drawFields(const TypeInfo& type, void* object, const std::string& path);
    void drawField(const FieldInfo& field, void* value, const std::string& path);
    // The widget of a value that takes one line; its label is there already.
    void drawValue(const TypeInfo& type, const FieldInfo& field, void* value, const std::string& path);
    void drawInteger(const TypeInfo& type, const FieldMeta& meta, void* value, const std::string& path);
    void drawReal(const TypeInfo& type, const FieldMeta& meta, void* value, const std::string& path);
    void drawEnum(const TypeInfo& type, void* value, const std::string& path);
    void drawVector(const TypeInfo& type, const FieldMeta& meta, void* value, const std::string& path);
    void drawRotation(void* value, const std::string& path);
    void drawText(std::string& text, const std::string& path);
    void drawOptional(const TypeInfo& type, const FieldInfo& field, void* optional, const std::string& path);

    void changed(const std::string& path, bool continuous);

    const Options* m_options = nullptr; // during draw
    std::optional<PropertyEdit> m_edit;
    // The angles of a rotation as the user has written them: several give the same quaternion, and the
    // others would take their place at each step.
    std::string m_anglesPath;
    math::Vec3 m_angles{0.0f};
    math::Quat m_anglesRotation = glm::identity<math::Quat>();
};

// "innerConeAngle" as people read it: "Inner cone angle".
[[nodiscard]] std::string labelOf(std::string_view fieldName);

} // namespace kay::editor
