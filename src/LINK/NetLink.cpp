#include "NetLink.h"
#include "../Memory/MemoryBus.h"

std::string NetLink::take_event() {
  std::string event;
  event.swap(event_);
  return event;
}

#ifndef _WIN32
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

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace {
constexpr uint8_t kVersion = 1;
constexpr uint64_t kPumpDots = 4096;
constexpr uint64_t kPatienceDots = 1u << 20;
constexpr uint64_t kNotYet = ~0ull;
constexpr auto kReplyTimeout = std::chrono::seconds(5);
constexpr auto kConnectTimeout = std::chrono::seconds(10);
constexpr int kWaitSliceMs = 15;

void unblock(int fd) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }

void drop(int &fd) {
  if (fd >= 0)
    ::close(fd);
  fd = -1;
}

#ifdef __linux__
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

bool parse_bluetooth(const std::string &text, uint8_t (&out)[6]) {
  unsigned v[6];
  char extra;
  if (text.size() != 17 ||
      std::sscanf(text.c_str(), "%2x:%2x:%2x:%2x:%2x:%2x%c", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &extra) != 6)
    return false;
  for (int i = 0; i < 6; i++)
    out[5 - i] = (uint8_t)v[i];
  return true;
}
} // namespace

bool NetLink::host(uint16_t port) {
  close();
  problem_.clear();
  listen_tcp_ = socket(AF_INET, SOCK_STREAM, 0);
  if (listen_tcp_ >= 0) {
    const int yes = 1;
    setsockopt(listen_tcp_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_port = htons(port);
    at.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(listen_tcp_, reinterpret_cast<sockaddr *>(&at), sizeof(at)) != 0 || listen(listen_tcp_, 1) != 0) {
      problem_ = std::string("Could not open the network port: ") + std::strerror(errno);
      drop(listen_tcp_);
    } else
      unblock(listen_tcp_);
  }
#ifdef __linux__
  listen_bt_ = socket(AF_BLUETOOTH, SOCK_STREAM, kRfcomm);
  if (listen_bt_ >= 0) {
    RfcommAddress at{};
    at.family = AF_BLUETOOTH;
    at.channel = kChannel;
    if (bind(listen_bt_, reinterpret_cast<sockaddr *>(&at), sizeof(at)) != 0 || listen(listen_bt_, 1) != 0)
      drop(listen_bt_);
    else
      unblock(listen_bt_);
  }
#endif
  if (listen_tcp_ < 0 && listen_bt_ < 0)
    return false;
  state_ = State::Hosting;
  return true;
}

bool NetLink::join(const std::string &typed) {
  close();
  problem_.clear();
  const size_t first = typed.find_first_not_of(" \t");
  if (first == std::string::npos) {
    problem_ = "Type your friend's address first";
    return false;
  }
  const std::string text = typed.substr(first, typed.find_last_not_of(" \t") - first + 1);

  int fd = -1, result = -1, error = 0;
  uint8_t mac[6];
  tcp_ = !parse_bluetooth(text, mac);
  if (!tcp_) {
#ifdef __linux__
    fd = socket(AF_BLUETOOTH, SOCK_STREAM, kRfcomm);
    if (fd >= 0) {
      unblock(fd);
      RfcommAddress to{};
      to.family = AF_BLUETOOTH;
      std::memcpy(to.bytes, mac, sizeof(mac));
      to.channel = kChannel;
      result = connect(fd, reinterpret_cast<sockaddr *>(&to), sizeof(to));
    }
    error = errno;
#else
    problem_ = "Bluetooth link needs Linux for now";
    return false;
#endif
  } else {
    std::string host = text, port = std::to_string(kPort);
    const size_t colon = text.find(':');
    if (colon != std::string::npos && colon == text.rfind(':')) {
      host = text.substr(0, colon);
      port = text.substr(colon + 1);
    }
    addrinfo hints{}, *found = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.c_str(), port.c_str(), &hints, &found) != 0 || !found) {
      problem_ = "No such address: " + text;
      return false;
    }
    fd = socket(found->ai_family, found->ai_socktype, found->ai_protocol);
    if (fd >= 0) {
      unblock(fd);
      result = connect(fd, found->ai_addr, found->ai_addrlen);
    }
    error = errno;
    freeaddrinfo(found);
  }
  if (fd < 0 || (result != 0 && error != EINPROGRESS && error != EAGAIN)) {
    problem_ = std::string("Could not connect: ") + std::strerror(error);
    drop(fd);
    return false;
  }
  fd_ = fd;
  name_ = text;
  since_ = Clock::now();
  state_ = State::Connecting;
  return true;
}

void NetLink::close(const std::string &reason) {
  drop(fd_);
  drop(listen_tcp_);
  drop(listen_bt_);
  state_ = State::Off;
  waiting_ = replied_ = asked_ = false;
  in_.clear();
  if (!reason.empty())
    problem_ = event_ = reason;
}

void NetLink::adopt(int fd) {
  fd_ = fd;
  unblock(fd_);
  const int yes = 1;
  if (tcp_)
    setsockopt(fd_, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
#ifdef SO_NOSIGPIPE
  setsockopt(fd_, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif
  in_.clear();
  waiting_ = replied_ = asked_ = false;
  seq_ = 0;
  since_ = Clock::now();
  state_ = State::Greeting;
  put('H', 0, kVersion);
}

void NetLink::update() {
  if (state_ == State::Hosting) {
    for (const int listener : {listen_tcp_, listen_bt_}) {
      if (listener < 0)
        continue;
      sockaddr_storage from{};
      socklen_t length = sizeof(from);
      const int fd = accept(listener, reinterpret_cast<sockaddr *>(&from), &length);
      if (fd < 0)
        continue;
      tcp_ = listener == listen_tcp_;
      name_ = "a Bluetooth device";
      if (tcp_) {
        char ip[INET_ADDRSTRLEN] = "?";
        inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in *>(&from)->sin_addr, ip, sizeof(ip));
        name_ = ip;
      }
      drop(listen_tcp_);
      drop(listen_bt_);
      adopt(fd);
      break;
    }
  } else if (state_ == State::Connecting) {
    pollfd ready{fd_, POLLOUT, 0};
    if (poll(&ready, 1, 0) > 0) {
      int error = 0;
      socklen_t length = sizeof(error);
      getsockopt(fd_, SOL_SOCKET, SO_ERROR, &error, &length);
      if (error)
        close(std::string("Could not connect: ") + std::strerror(error));
      else
        adopt(fd_);
    } else if (Clock::now() - since_ > kConnectTimeout)
      close("Could not connect: no answer");
  } else if (state_ != State::Off) {
    pump();
    if (state_ == State::Greeting && Clock::now() - since_ > kConnectTimeout)
      close("Could not connect: that is not a LearnBoy link");
  }
}

void NetLink::pump() {
  if (state_ != State::Greeting && state_ != State::Connected)
    return;
  bool lost = false;
  uint8_t chunk[192];
  for (int reads = 0; reads < 8; reads++) {
    const ssize_t got = recv(fd_, chunk, sizeof(chunk), 0);
    if (got > 0) {
      in_.insert(in_.end(), chunk, chunk + got);
      continue;
    }
    lost = got == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR);
    break;
  }
  size_t at = 0;
  while (state_ != State::Off && in_.size() - at >= 3) {
    const uint8_t kind = in_[at], seq = in_[at + 1], value = in_[at + 2];
    at += 3;
    handle(kind, seq, value);
  }
  if (state_ == State::Off)
    return;
  in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(at));
  if (lost)
    close("Your friend disconnected");
}

void NetLink::handle(uint8_t kind, uint8_t seq, uint8_t value) {
  if (kind == 'H') {
    if (value != kVersion)
      close("Your friend has a different LearnBoy version");
    else if (state_ == State::Greeting) {
      state_ = State::Connected;
      event_ = "Connected to " + name_;
    }
  } else if (kind == 'Q' && state_ == State::Connected) {
    if (waiting_ && !replied_) {
      put('R', seq, 0xFF);
      return;
    }
    if (asked_)
      put('R', ask_seq_, 0xFF);
    asked_ = true;
    ask_seq_ = seq;
    ask_value_ = value;
    ask_dots_ = kNotYet;
  } else if (kind == 'R' && state_ == State::Connected) {
    if (waiting_ && seq == seq_) {
      replied_ = true;
      reply_ = value;
    }
  } else
    close("That connection is not speaking LearnBoy");
}

void NetLink::put(uint8_t kind, uint8_t seq, uint8_t value) {
  if (fd_ < 0)
    return;
  const uint8_t frame[3] = {kind, seq, value};
  if (::send(fd_, frame, sizeof(frame), MSG_NOSIGNAL) != static_cast<ssize_t>(sizeof(frame)))
    close("Your friend disconnected");
}

void NetLink::send(uint8_t out) {
  waiting_ = state_ == State::Connected;
  if (!waiting_)
    return;
  if (asked_) {
    asked_ = false;
    put('R', ask_seq_, 0xFF);
  }
  replied_ = false;
  since_ = Clock::now();
  put('Q', ++seq_, out);
}

bool NetLink::receive(uint8_t &in) {
  if (!waiting_)
    return true;
  if (!replied_) {
    pollfd ready{fd_, POLLIN, 0};
    if (poll(&ready, 1, kWaitSliceMs) > 0)
      pump();
  }
  if (replied_)
    in = reply_;
  else if (!waiting_ || Clock::now() - since_ > kReplyTimeout)
    in = 0xFF;
  else
    return false;
  waiting_ = replied_ = false;
  return true;
}

void NetLink::answer(MemoryBus &bus, uint64_t dots) {
  uint8_t reply = 0xFF;
  if (bus.link_listening())
    reply = bus.link_clocked(ask_value_);
  else if (!bus.link_driving()) {
    if (ask_dots_ == kNotYet)
      ask_dots_ = dots;
    if (dots - ask_dots_ < kPatienceDots)
      return;
  }
  asked_ = false;
  put('R', ask_seq_, reply);
}

void NetLink::service(MemoryBus &bus, uint64_t dots) {
  if (state_ != State::Connected)
    return;
  if (dots - pump_dots_ >= kPumpDots) {
    pump_dots_ = dots;
    pump();
  }
  if (asked_)
    answer(bus, dots);
}

void NetLink::idle(MemoryBus &bus, uint64_t dots, int milliseconds) {
  pollfd ready{fd_, POLLIN, 0};
  if (poll(&ready, 1, milliseconds) > 0)
    pump();
  if (state_ == State::Connected && asked_)
    answer(bus, dots);
}

std::vector<std::string> NetLink::addresses() {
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

std::vector<std::string> NetLink::bluetooth_addresses() {
  std::vector<std::string> found;
#ifdef __linux__
  int fd = socket(AF_BLUETOOTH, SOCK_RAW, kHci);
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
  drop(fd);
#endif
  return found;
}

#else

bool NetLink::host(uint16_t) {
  problem_ = "Network link is not ready on Windows yet";
  return false;
}
bool NetLink::join(const std::string &) { return host(kPort); }
void NetLink::close(const std::string &) { state_ = State::Off; }
void NetLink::update() {}
void NetLink::idle(MemoryBus &, uint64_t, int) {}
std::vector<std::string> NetLink::addresses() { return {}; }
std::vector<std::string> NetLink::bluetooth_addresses() { return {}; }
void NetLink::send(uint8_t) {}
bool NetLink::receive(uint8_t &) { return true; }
void NetLink::service(MemoryBus &, uint64_t) {}

#endif
