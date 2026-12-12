#include "email_cleaner/socket_support.hpp"

#include <cstring>
#include <mutex>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

namespace email_cleaner {

void initializeSockets() {
#ifdef _WIN32
  static std::once_flag started;
  std::call_once(started, [] {
    WSADATA data{};
    WSAStartup(MAKEWORD(2, 2), &data);
  });
#endif
}

SocketHandle openSocket(int family, int type, int protocol) {
  initializeSockets();
  return ::socket(family, type, protocol);
}

void closeSocket(SocketHandle handle) {
  if (handle == invalidSocket) {
    return;
  }
#ifdef _WIN32
  ::closesocket(handle);
#else
  ::close(handle);
#endif
}

void setSocketTimeouts(SocketHandle handle, int seconds) {
#ifdef _WIN32
  const DWORD milliseconds = static_cast<DWORD>(seconds) * 1000;
  setsockopt(handle, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&milliseconds), sizeof(milliseconds));
  setsockopt(handle, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&milliseconds), sizeof(milliseconds));
#else
  timeval timeout{seconds, 0};
  setsockopt(handle, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  setsockopt(handle, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
#endif
}

bool waitUntilReadable(SocketHandle handle, int seconds) {
  fd_set readable;
  FD_ZERO(&readable);
  FD_SET(handle, &readable);
  timeval timeout{seconds, 0};
#ifdef _WIN32
  const int highestHandle = 0;  // Ignored by Winsock.
#else
  const int highestHandle = handle + 1;
#endif
  return ::select(highestHandle, &readable, nullptr, nullptr, &timeout) > 0;
}

bool makeUnixSocketAddress(const std::filesystem::path& path, sockaddr_un& address) {
  address = {};
  address.sun_family = AF_UNIX;
  // On Windows the narrow form is UTF-8, because the program's manifest asks for that code page.
  const std::string text = path.string();
  if (text.size() >= sizeof(address.sun_path)) {
    return false;
  }
  std::memcpy(address.sun_path, text.c_str(), text.size() + 1);
  return true;
}

void removeSocketFile(const std::filesystem::path& path) {
#ifdef _WIN32
  // A socket file is a reparse point that std::filesystem cannot always inspect; delete it directly.
  DeleteFileW(path.c_str());
#else
  std::error_code ignored;
  std::filesystem::remove(path, ignored);
#endif
}

void restrictSocketFileToOwner(const std::filesystem::path& path) {
#ifndef _WIN32
  std::filesystem::permissions(path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                               std::filesystem::perm_options::replace);
#else
  (void)path;
#endif
}

}  // namespace email_cleaner
