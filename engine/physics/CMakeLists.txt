# SPDX-License-Identifier: MIT
add_library(kay-physics STATIC)
add_library(kay::physics ALIAS kay-physics)

target_sources(kay-physics
    PRIVATE
        src/Character.cpp
        src/CollisionLayer.cpp
        src/CollisionShape.cpp
        src/Impacts.cpp
        src/Impacts.h
        src/Jolt.h
        src/JoltJobs.cpp
        src/JoltJobs.h
        src/LayerFilters.h
        src/PhysicsLibrary.cpp
        src/PhysicsWorld.cpp
        src/ShapeImpl.h
        src/Surface.cpp
        src/WorldImpl.h
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/physics/Character.h
            include/kay/physics/CollisionLayer.h
            include/kay/physics/CollisionShape.h
            include/kay/physics/PhysicsLibrary.h
            include/kay/physics/PhysicsWorld.h
            include/kay/physics/Surface.h)

# physics knows neither the scene nor render: game puts the bodies of the entities in its world, and the programs draw
# its shapes. Its public headers do not include Jolt's.
target_link_libraries(kay-physics
    PUBLIC kay::core kay::math
    PRIVATE Jolt::Jolt kay-engine-options)
