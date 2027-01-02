# SPDX-License-Identifier: MIT
add_library(kay-net STATIC)
add_library(kay::net ALIAS kay-net)

target_sources(kay-net
    PRIVATE
        src/Address.cpp
        src/BitStream.cpp
        src/LocalGames.cpp
        src/MemoryNetwork.cpp
        src/NetworkLibrary.cpp
        src/Session.cpp
        src/SharedEvents.cpp
        src/SharedTypes.cpp
        src/SharedWorld.cpp
        src/Sockets.h
        src/Steam.h
        src/Text.cpp
        src/Text.h
        src/Transport.cpp
        src/UdpSocket.cpp
        src/ValueCodec.cpp
        src/UdpSocket.h
    PUBLIC
        FILE_SET HEADERS
        BASE_DIRS include
        FILES
            include/kay/net/Address.h
            include/kay/net/BitStream.h
            include/kay/net/LocalGames.h
            include/kay/net/MemoryNetwork.h
            include/kay/net/NetworkLibrary.h
            include/kay/net/Session.h
            include/kay/net/SharedEvents.h
            include/kay/net/SharedTypes.h
            include/kay/net/SharedWorld.h
            include/kay/net/Transport.h)

# Its public headers do not include those of GameNetworkingSockets.
target_link_libraries(kay-net
    PUBLIC kay::core kay::math kay::scene
    PRIVATE kay-gns kay-engine-options)
if(WIN32)
    target_link_libraries(kay-net PRIVATE ws2_32)
endif()
