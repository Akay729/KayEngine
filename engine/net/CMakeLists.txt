# SPDX-License-Identifier: MIT
add_library(kay-net STATIC)
add_library(kay::net ALIAS kay-net)

target_sources(kay-net
    PRIVATE
        src/Address.cpp
        src/MemoryNetwork.cpp
        src/NetworkLibrary.cpp
        src/Sockets.h
        src/Steam.h
        src/Transport.cpp
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/net/Address.h
            include/kay/net/MemoryNetwork.h
            include/kay/net/NetworkLibrary.h
            include/kay/net/Transport.h)

# Its public headers do not include those of GameNetworkingSockets.
target_link_libraries(kay-net
    PUBLIC kay::core
    PRIVATE kay-gns kay-engine-options)
if(WIN32)
    target_link_libraries(kay-net PRIVATE ws2_32)
endif()
