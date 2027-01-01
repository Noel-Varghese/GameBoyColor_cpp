#include "../Net.h"
#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#if defined(__linux__) && !defined(__ANDROID__)
#define LEARNBOY_RFCOMM
#endif

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace platform {
namespace {
#ifdef LEARNBOY_RFCOMM
constexpr int kRfcomm = 3;
constexpr int kHci = 1;
constexpr int kAdapters = 16;
constexpr uint32_t kAdapterUp = 1;
constexpr unsigned long kAdapterInfo = _IOR('H', 211, int);
struct RfcommAddress {
  sa_family_t family;
  uint8_t bytes[6];
  uint8_t channel;
};
#endif

int native(Socket socket) { return static_cast<int>(socket); }

void unblock(int fd) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }

bool pending(int error) { return error == EINPROGRESS || error == EAGAIN; }

std::string could_not_connect(int error) { return std::string("Could not connect: ") + std::strerror(error); }
}

Socket tcp_listen(uint16_t port, std::string &problem) {
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0)
    return kNoSocket;
  const int yes = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  sockaddr_in at{};
  at.sin_family = AF_INET;
  at.sin_port = htons(port);
  at.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(fd, reinterpret_cast<sockaddr *>(&at), sizeof(at)) != 0 || listen(fd, 1) != 0) {
    problem = std::string("Could not open the network port: ") + std::strerror(errno);
    ::close(fd);
    return kNoSocket;
  }
  unblock(fd);
  return fd;
}

Socket tcp_connect(const std::string &host, const std::string &port, std::string &problem) {
  addrinfo hints{}, *found = nullptr;
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(host.c_str(), port.c_str(), &hints, &found) != 0 || !found) {
    problem = "No such address: " + host;
    return kNoSocket;
  }
  int fd = ::socket(found->ai_family, found->ai_socktype, found->ai_protocol);
  int result = -1;
  if (fd >= 0) {
    unblock(fd);
    result = connect(fd, found->ai_addr, found->ai_addrlen);
  }
  const int error = errno;
  freeaddrinfo(found);
  if (fd < 0 || (result != 0 && !pending(error))) {
    problem = could_not_connect(error);
    if (fd >= 0)
      ::close(fd);
    return kNoSocket;
  }
  return fd;
}

Socket bluetooth_listen(uint8_t channel) {
#ifdef LEARNBOY_RFCOMM
  int fd = ::socket(AF_BLUETOOTH, SOCK_STREAM, kRfcomm);
  if (fd < 0)
    return kNoSocket;
  RfcommAddress at{};
  at.family = AF_BLUETOOTH;
  at.channel = channel;
  if (bind(fd, reinterpret_cast<sockaddr *>(&at), sizeof(at)) != 0 || listen(fd, 1) != 0) {
    ::close(fd);
    return kNoSocket;
  }
  unblock(fd);
  return fd;
#else
  (void)channel;
  return kNoSocket;
#endif
}

Socket bluetooth_connect(const uint8_t (&mac)[6], uint8_t channel, std::string &problem) {
#ifdef LEARNBOY_RFCOMM
  int fd = ::socket(AF_BLUETOOTH, SOCK_STREAM, kRfcomm);
  int result = -1;
  if (fd >= 0) {
    unblock(fd);
    RfcommAddress to{};
    to.family = AF_BLUETOOTH;
    std::memcpy(to.bytes, mac, sizeof(to.bytes));
    to.channel = channel;
    result = connect(fd, reinterpret_cast<sockaddr *>(&to), sizeof(to));
  }
  const int error = errno;
  if (fd < 0 || (result != 0 && !pending(error))) {
    problem = could_not_connect(error);
    if (fd >= 0)
      ::close(fd);
    return kNoSocket;
  }
  return fd;
#else
  (void)mac;
  (void)channel;
  problem = "Bluetooth link needs Linux for now";
  return kNoSocket;
#endif
}

Socket accept_from(Socket listener, std::string &name) {
  sockaddr_storage from{};
  socklen_t length = sizeof(from);
  const int fd = accept(native(listener), reinterpret_cast<sockaddr *>(&from), &length);
  if (fd < 0)
    return kNoSocket;
  name.clear();
  if (from.ss_family == AF_INET) {
    char ip[INET_ADDRSTRLEN] = "?";
    inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in *>(&from)->sin_addr, ip, sizeof(ip));
    name = ip;
  }
  return fd;
}

void prepare(Socket socket, bool tcp) {
  const int fd = native(socket);
  unblock(fd);
  const int yes = 1;
  if (tcp)
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
#ifdef SO_NOSIGPIPE
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif
}

bool write_all(Socket socket, const uint8_t *data, int size) {
  return ::send(native(socket), data, size, MSG_NOSIGNAL) == size;
}

int read_some(Socket socket, uint8_t *data, int size) {
  const ssize_t got = recv(native(socket), data, size, 0);
  if (got > 0)
    return static_cast<int>(got);
  if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
    return 0;
  return -1;
}

bool readable(Socket socket, int milliseconds) {
  pollfd ready{native(socket), POLLIN, 0};
  return poll(&ready, 1, milliseconds) > 0;
}

int connect_progress(Socket socket, std::string &problem) {
  pollfd ready{native(socket), POLLOUT, 0};
  if (poll(&ready, 1, 0) <= 0)
    return 0;
  int error = 0;
  socklen_t length = sizeof(error);
  getsockopt(native(socket), SOL_SOCKET, SO_ERROR, &error, &length);
  if (!error)
    return 1;
  problem = could_not_connect(error);
  return -1;
}

void drop(Socket &socket) {
  if (socket != kNoSocket)
    ::close(native(socket));
  socket = kNoSocket;
}

bool bluetooth_supported() {
#ifdef LEARNBOY_RFCOMM
  return true;
#else
  return false;
#endif
}

std::vector<std::string> ip_addresses() {
  std::vector<std::string> found;
  ifaddrs *list = nullptr;
  if (getifaddrs(&list) != 0)
    return found;
  for (const ifaddrs *it = list; it; it = it->ifa_next) {
    if (!it->ifa_addr || it->ifa_addr->sa_family != AF_INET || !(it->ifa_flags & IFF_UP) ||
        (it->ifa_flags & IFF_LOOPBACK))
      continue;
    char ip[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in *>(it->ifa_addr)->sin_addr, ip, sizeof(ip));
    found.push_back(std::string(ip) + "   (" + it->ifa_name + ")");
  }
  freeifaddrs(list);
  return found;
}

std::vector<std::string> bluetooth_addresses() {
  std::vector<std::string> found;
#ifdef LEARNBOY_RFCOMM
  int fd = ::socket(AF_BLUETOOTH, SOCK_RAW, kHci);
  if (fd < 0)
    return found;
  for (uint16_t id = 0; id < kAdapters; id++) {
    alignas(4) uint8_t info[256] = {};
    std::memcpy(info, &id, sizeof(id));
    if (ioctl(fd, kAdapterInfo, info) != 0)
      continue;
    const uint8_t *mac = info + 10;
    uint32_t flags = 0;
    std::memcpy(&flags, info + 16, sizeof(flags));
    if (!(flags & kAdapterUp))
      continue;
    char text[18];
    std::snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X", mac[5], mac[4], mac[3], mac[2], mac[1], mac[0]);
    found.push_back(text);
  }
  ::close(fd);
#endif
  return found;
}

}
