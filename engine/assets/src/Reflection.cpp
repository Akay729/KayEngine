// SPDX-License-Identifier: MIT
#include "kay/assets/Reflection.h"

namespace kay::assets
{
namespace
{

// Half a turn: a cone wider than this would shine behind the light.
constexpr f64 kLargestConeAngle = 1.5707963267948966;

} // namespace

KAY_REFLECT_ENUM(LightType, "assets.LightType", KAY_ENUM_VALUE(Directional, "directional"),
                 KAY_ENUM_VALUE(Point, "point"), KAY_ENUM_VALUE(Spot, "spot"))

KAY_REFLECT_ENUM(BakeMode, "assets.BakeMode", KAY_ENUM_VALUE(Mixed, "mixed"), KAY_ENUM_VALUE(Baked, "baked"),
                 KAY_ENUM_VALUE(Realtime, "realtime"))

KAY_REFLECT(
    Light, "assets.Light", 1,
    KAY_FIELD(name, .description = "For logs and tools", .flags = FieldFlags::OmitDefault),
    KAY_FIELD(type, .description = "Where it shines: from a point, in a cone, or everywhere from one side"),
    KAY_FIELD(color, .description = "Its color, without its strength", .min = 0.0, .hint = FieldHint::Color),
    KAY_FIELD(intensity, .description = "How strong it is; in lux for a directional light", .unit = "cd",
              .min = 0.0),
    KAY_FIELD(range, .description = "How far it reaches; 0 for no limit", .unit = "m", .min = 0.0,
              .flags = FieldFlags::OmitDefault),
    KAY_FIELD(innerConeAngle, .description = "Where a spot starts to fade, from its axis", .unit = "rad",
              .min = 0.0, .max = kLargestConeAngle, .hint = FieldHint::Angle,
              .flags = FieldFlags::OmitDefault),
    KAY_FIELD(outerConeAngle, .description = "Where a spot ends, from its axis", .unit = "rad", .min = 0.0,
              .max = kLargestConeAngle, .hint = FieldHint::Angle, .flags = FieldFlags::OmitDefault),
    KAY_FIELD(castsShadow, .description = "Casts a shadow: at most one light does",
              .flags = FieldFlags::OmitDefault),
    KAY_FIELD(bakeMode,
              .description = "What the lightmaps have of it: its bounces (mixed), all (baked) or nothing "
                             "(realtime)",
              .flags = FieldFlags::OmitDefault))

KAY_REFLECT_ENUM(AlphaMode, "assets.AlphaMode", KAY_ENUM_VALUE(Opaque, "opaque"),
                 KAY_ENUM_VALUE(Mask, "mask"), KAY_ENUM_VALUE(Blend, "blend"))

} // namespace kay::assets
