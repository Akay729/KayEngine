// SPDX-License-Identifier: MIT
// The sockets of the system, which Windows and the others declare in different headers.
#pragma once

#ifdef _WIN32
#    include <winsock2.h>
// After the one above, which it needs.
#    include <ws2tcpip.h>
#else
#    include <arpa/inet.h>
#    include <netinet/in.h>
#    include <sys/socket.h>
#    include <unistd.h>
#endif
