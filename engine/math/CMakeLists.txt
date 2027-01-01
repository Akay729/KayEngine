# SPDX-License-Identifier: MIT
add_library(kay-math STATIC)
add_library(kay::math ALIAS kay-math)

target_sources(kay-math
    PRIVATE
        src/Bounds.cpp
        src/Cubemap.cpp
        src/Math.cpp
        src/Pose.cpp
        src/Reflection.cpp
        src/SphericalHarmonics.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/math/Bounds.h
            include/kay/math/Cubemap.h
            include/kay/math/Math.h
            include/kay/math/Pose.h
            include/kay/math/Reflection.h
            include/kay/math/SphericalHarmonics.h)

# GLM is PUBLIC: the types of kay::math are GLM's, and its configuration macros (on kay-glm) must reach every
# file that includes it.
target_link_libraries(kay-math
    PUBLIC kay::core kay-glm
    PRIVATE kay-engine-options)
