#include "../Net.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>

namespace platform {
namespace {
bool started() {
  static const bool ok = [] {
    WSADATA data;
    return WSAStartup(MAKEWORD(2, 2), &data) == 0;
  }();
  return ok;
}

SOCKET native(Socket socket) { return static_cast<SOCKET>(socket); }

void unblock(SOCKET socket) {
  u_long on = 1;
  ioctlsocket(socket, FIONBIO, &on);
}

std::string utf8(const wchar_t *wide) {
  const int size = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
  if (size <= 1)
    return "";
  std::string text(size, '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide, -1, &text[0], size, nullptr, nullptr);
  text.resize(size - 1);
  return text;
}

std::string describe(int error) {
  wchar_t wide[256] = {};
  FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0, wide, 255, nullptr);
  std::string text = utf8(wide);
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
    text.pop_back();
  return text.empty() ? "error " + std::to_string(error) : text;
}
}

Socket tcp_listen(uint16_t port, std::string &problem) {
  if (!started()) {
    problem = "Windows networking did not start";
    return kNoSocket;
  }
  const SOCKET fd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (fd == INVALID_SOCKET)
    return kNoSocket;
  sockaddr_in at{};
  at.sin_family = AF_INET;
  at.sin_port = htons(port);
  at.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(fd, reinterpret_cast<sockaddr *>(&at), sizeof(at)) != 0 || listen(fd, 1) != 0) {
    problem = "Could not open the network port: " + describe(WSAGetLastError());
    closesocket(fd);
    return kNoSocket;
  }
  unblock(fd);
  return static_cast<Socket>(fd);
}

Socket tcp_connect(const std::string &host, const std::string &port, std::string &problem) {
  addrinfo hints{}, *found = nullptr;
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  if (!started() || getaddrinfo(host.c_str(), port.c_str(), &hints, &found) != 0 || !found) {
    problem = "No such address: " + host;
    return kNoSocket;
  }
  const SOCKET fd = ::socket(found->ai_family, found->ai_socktype, found->ai_protocol);
  int result = SOCKET_ERROR;
  if (fd != INVALID_SOCKET) {
    unblock(fd);
    result = connect(fd, found->ai_addr, static_cast<int>(found->ai_addrlen));
  }
  const int error = WSAGetLastError();
  freeaddrinfo(found);
  if (fd == INVALID_SOCKET || (result != 0 && error != WSAEWOULDBLOCK && error != WSAEINPROGRESS)) {
    problem = "Could not connect: " + describe(error);
    if (fd != INVALID_SOCKET)
      closesocket(fd);
    return kNoSocket;
  }
  return static_cast<Socket>(fd);
}

Socket bluetooth_listen(uint8_t) { return kNoSocket; }

Socket bluetooth_connect(const uint8_t (&)[6], uint8_t, std::string &problem) {
  problem = "Bluetooth link needs Linux for now";
  return kNoSocket;
}

Socket accept_from(Socket listener, std::string &name) {
  sockaddr_in from{};
  int length = sizeof(from);
  const SOCKET fd = accept(native(listener), reinterpret_cast<sockaddr *>(&from), &length);
  if (fd == INVALID_SOCKET)
    return kNoSocket;
  char ip[INET_ADDRSTRLEN] = "?";
  inet_ntop(AF_INET, &from.sin_addr, ip, sizeof(ip));
  name = ip;
  return static_cast<Socket>(fd);
}

void prepare(Socket socket, bool tcp) {
  unblock(native(socket));
  const BOOL yes = TRUE;
  if (tcp)
    setsockopt(native(socket), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&yes), sizeof(yes));
}

bool write_all(Socket socket, const uint8_t *data, int size) {
  return ::send(native(socket), reinterpret_cast<const char *>(data), size, 0) == size;
}

int read_some(Socket socket, uint8_t *data, int size) {
  const int got = recv(native(socket), reinterpret_cast<char *>(data), size, 0);
  if (got > 0)
    return got;
  if (got == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK)
    return 0;
  return -1;
}

bool readable(Socket socket, int milliseconds) {
  if (socket == kNoSocket) {
    Sleep(milliseconds);
    return false;
  }
  fd_set ready;
  FD_ZERO(&ready);
  FD_SET(native(socket), &ready);
  timeval wait{milliseconds / 1000, (milliseconds % 1000) * 1000};
  return select(0, &ready, nullptr, nullptr, &wait) > 0;
}

int connect_progress(Socket socket, std::string &problem) {
  fd_set good, bad;
  FD_ZERO(&good);
  FD_ZERO(&bad);
  FD_SET(native(socket), &good);
  FD_SET(native(socket), &bad);
  timeval now{0, 0};
  if (select(0, nullptr, &good, &bad, &now) <= 0)
    return 0;
  int error = 0;
  int length = sizeof(error);
  getsockopt(native(socket), SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&error), &length);
  if (!error && FD_ISSET(native(socket), &good))
    return 1;
  problem = "Could not connect: " + describe(error);
  return -1;
}

void drop(Socket &socket) {
  if (socket != kNoSocket)
    closesocket(native(socket));
  socket = kNoSocket;
}

bool bluetooth_supported() { return false; }

std::vector<std::string> ip_addresses() {
  std::vector<std::string> found;
  if (!started())
    return found;
  ULONG size = 16 * 1024;
  std::vector<unsigned char> memory;
  ULONG status = ERROR_BUFFER_OVERFLOW;
  for (int tries = 0; tries < 3 && status == ERROR_BUFFER_OVERFLOW; tries++) {
    memory.resize(size);
    status = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                  nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES *>(memory.data()), &size);
  }
  if (status != NO_ERROR)
    return found;
  for (const IP_ADAPTER_ADDRESSES *it = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(memory.data()); it; it = it->Next) {
    if (it->OperStatus != IfOperStatusUp || it->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
      continue;
    for (const IP_ADAPTER_UNICAST_ADDRESS *one = it->FirstUnicastAddress; one; one = one->Next) {
      if (one->Address.lpSockaddr->sa_family != AF_INET)
        continue;
      char ip[INET_ADDRSTRLEN] = {};
      inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in *>(one->Address.lpSockaddr)->sin_addr, ip, sizeof(ip));
      found.push_back(std::string(ip) + "   (" + utf8(it->FriendlyName) + ")");
    }
  }
  return found;
}

std::vector<std::string> bluetooth_addresses() { return {}; }

}
