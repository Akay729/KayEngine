// SPDX-License-Identifier: MIT
#include "kay/scene/Reflection.h"

#include "kay/math/Reflection.h"

namespace kay::scene
{

// The ranges are those of real cameras, and of what the renderer can show.
KAY_REFLECT(Camera, "scene.Camera", 1, KAY_FIELD(position, .description = "Where it is", .unit = "m"),
            KAY_FIELD(yaw, .description = "How far it is turned to the left", .unit = "rad",
                      .hint = FieldHint::Angle),
            KAY_FIELD(pitch, .description = "How far it looks up", .unit = "rad", .min = -kMaxPitch,
                      .max = kMaxPitch, .hint = FieldHint::Angle),
            KAY_FIELD(verticalFov, .description = "How much it sees from top to bottom", .unit = "rad",
                      .min = math::radians(1.0f), .max = math::radians(170.0f), .hint = FieldHint::Angle),
            KAY_FIELD(nearPlane, .description = "What is nearer is not drawn", .unit = "m", .min = 0.001,
                      .max = 10.0),
            KAY_FIELD(aperture,
                      .description = "The f-number of the lens: twice as large, a quarter of the light",
                      .min = 0.5, .max = 64.0),
            KAY_FIELD(shutterTime, .description = "How long the light comes in", .unit = "s", .min = 0.00001,
                      .max = 60.0),
            KAY_FIELD(iso, .description = "The sensitivity of the sensor", .min = 1.0, .max = 1000000.0))

KAY_REFLECT(Name, "scene.Name", 1, KAY_FIELD(text, .description = "For logs and tools"))

} // namespace kay::scene
