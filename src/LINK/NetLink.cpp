#include "NetLink.h"
#include "../Memory/MemoryBus.h"
#include <algorithm>
#include <cstdio>

namespace {
constexpr uint8_t kVersion = 2;
constexpr uint64_t kPumpDots = 4096;
constexpr uint64_t kPatienceDots = 1u << 20;
constexpr uint64_t kNotYet = ~0ull;
constexpr uint64_t kByteDots = 4096;
constexpr uint64_t kGapUnit = 512;
constexpr uint64_t kGapCap = 1u << 22;
constexpr auto kStandingStill = std::chrono::milliseconds(100);
constexpr auto kReplyTimeout = std::chrono::seconds(5);
constexpr auto kConnectTimeout = std::chrono::seconds(10);
constexpr int kWaitSliceMs = 15;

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

std::string NetLink::take_event() {
  std::string event;
  event.swap(event_);
  return event;
}

std::vector<std::string> NetLink::addresses() { return platform::ip_addresses(); }

std::vector<std::string> NetLink::bluetooth_addresses() { return platform::bluetooth_addresses(); }

bool NetLink::host(uint16_t port) {
  close();
  problem_.clear();
  listen_tcp_ = platform::tcp_listen(port, problem_);
  listen_bt_ = platform::bluetooth_listen(kChannel);
  if (listen_tcp_ == platform::kNoSocket && listen_bt_ == platform::kNoSocket)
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

  uint8_t mac[6];
  tcp_ = !parse_bluetooth(text, mac);
  if (!tcp_)
    fd_ = platform::bluetooth_connect(mac, kChannel, problem_);
  else {
    std::string host = text, port = std::to_string(kPort);
    const size_t colon = text.find(':');
    if (colon != std::string::npos && colon == text.rfind(':')) {
      host = text.substr(0, colon);
      port = text.substr(colon + 1);
    }
    fd_ = platform::tcp_connect(host, port, problem_);
  }
  if (fd_ == platform::kNoSocket)
    return false;
  name_ = text;
  since_ = Clock::now();
  state_ = State::Connecting;
  return true;
}

void NetLink::close(const std::string &reason) {
  platform::drop(fd_);
  platform::drop(listen_tcp_);
  platform::drop(listen_bt_);
  state_ = State::Off;
  waiting_ = replied_ = asked_ = false;
  in_.clear();
  if (!reason.empty())
    problem_ = event_ = reason;
}

void NetLink::adopt(platform::Socket socket) {
  fd_ = socket;
  platform::prepare(fd_, tcp_);
  in_.clear();
  waiting_ = replied_ = asked_ = false;
  seq_ = 0;
  mark_ = now_;
  gap_ = ask_gap_ = 0;
  since_ = Clock::now();
  state_ = State::Greeting;
  put('H', 0, kVersion);
}

void NetLink::update() {
  if (state_ == State::Hosting) {
    for (const platform::Socket listener : {listen_tcp_, listen_bt_}) {
      if (listener == platform::kNoSocket)
        continue;
      std::string from;
      const platform::Socket peer = platform::accept_from(listener, from);
      if (peer == platform::kNoSocket)
        continue;
      tcp_ = listener == listen_tcp_;
      name_ = tcp_ ? from : "a Bluetooth device";
      platform::drop(listen_tcp_);
      platform::drop(listen_bt_);
      adopt(peer);
      break;
    }
  } else if (state_ == State::Connecting) {
    std::string why;
    const int progress = platform::connect_progress(fd_, why);
    if (progress > 0)
      adopt(fd_);
    else if (progress < 0)
      close(why);
    else if (Clock::now() - since_ > kConnectTimeout)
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
    const int got = platform::read_some(fd_, chunk, sizeof(chunk));
    if (got > 0) {
      in_.insert(in_.end(), chunk, chunk + got);
      continue;
    }
    lost = got < 0;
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
    ask_gap_ = gap_;
    ask_dots_ = kNotYet;
  } else if (kind == 'T' && state_ == State::Connected) {
    gap_ = (static_cast<uint64_t>(seq) << 8 | value) * kGapUnit;
  } else if (kind == 'R' && state_ == State::Connected) {
    if (waiting_ && seq == seq_) {
      replied_ = true;
      reply_ = value;
    }
  } else
    close("That connection is not speaking LearnBoy");
}

void NetLink::put(uint8_t kind, uint8_t seq, uint8_t value) {
  if (fd_ == platform::kNoSocket)
    return;
  const uint8_t frame[3] = {kind, seq, value};
  if (!platform::write_all(fd_, frame, sizeof(frame)))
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
  const uint64_t gap = std::min(now_ - mark_ + kByteDots, kGapCap) / kGapUnit;
  put('T', static_cast<uint8_t>(gap >> 8), static_cast<uint8_t>(gap));
  put('Q', ++seq_, out);
}

bool NetLink::receive(uint8_t &in) {
  if (!waiting_)
    return true;
  if (!replied_) {
    if (platform::readable(fd_, kWaitSliceMs))
      pump();
  }
  if (replied_)
    in = reply_;
  else if (!waiting_ || Clock::now() - since_ > kReplyTimeout)
    in = 0xFF;
  else
    return false;
  waiting_ = replied_ = false;
  mark_ = now_;
  return true;
}

void NetLink::answer(MemoryBus &bus, uint64_t dots) {
  if (dots - mark_ < ask_gap_ && Clock::now() - moved_ < kStandingStill)
    return;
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
  mark_ = dots;
  put('R', ask_seq_, reply);
}

void NetLink::service(MemoryBus &bus, uint64_t dots) {
  if (state_ != State::Connected)
    return;
  now_ = dots;
  if (dots - pump_dots_ >= kPumpDots) {
    pump_dots_ = dots;
    moved_ = Clock::now();
    pump();
  }
  if (asked_)
    answer(bus, dots);
}

void NetLink::idle(MemoryBus &bus, uint64_t dots, int milliseconds) {
  now_ = dots;
  if (platform::readable(fd_, milliseconds))
    pump();
  if (state_ == State::Connected && asked_)
    answer(bus, dots);
}
