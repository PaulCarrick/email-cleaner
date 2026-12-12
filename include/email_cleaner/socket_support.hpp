#pragma once

#include <cstdint>
#include <filesystem>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <afunix.h>
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace email_cleaner {

// Sockets work almost the same everywhere; these cover the differences on Windows (Winsock).

#ifdef _WIN32
using SocketHandle = SOCKET;
inline constexpr SocketHandle invalidSocket = INVALID_SOCKET;
#else
using SocketHandle = int;
inline constexpr SocketHandle invalidSocket = -1;
#endif

// Starts Winsock once per process; does nothing elsewhere. Every function here calls it.
void initializeSockets();

SocketHandle openSocket(int family, int type, int protocol);
void closeSocket(SocketHandle handle);

// Gives up on a receive (and a send) that takes longer than this.
void setSocketTimeouts(SocketHandle handle, int seconds);

// Waits up to the given time for a connection or data; true when the socket is ready to read.
bool waitUntilReadable(SocketHandle handle, int seconds);

// A Unix domain socket address for a path; false when the path is too long. Windows 10 (1803)
// and later support these too.
bool makeUnixSocketAddress(const std::filesystem::path& path, sockaddr_un& address);

// Removes a socket file left by an earlier run.
void removeSocketFile(const std::filesystem::path& path);

// Lets only this user connect to the socket (on Windows its folder in AppData already does).
void restrictSocketFileToOwner(const std::filesystem::path& path);

}  // namespace email_cleaner
