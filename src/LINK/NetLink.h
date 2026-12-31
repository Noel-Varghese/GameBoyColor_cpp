#pragma once
#include "SerialPeer.h"
#include "../../PLATFORM/Net.h"
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

class NetLink : public SerialPeer {
public:
  static constexpr uint16_t kPort = 8765;
  static constexpr uint8_t kChannel = 22;
  enum class State { Off, Hosting, Connecting, Greeting, Connected };

  NetLink() = default;
  NetLink(const NetLink &) = delete;
  NetLink &operator=(const NetLink &) = delete;
  ~NetLink() override { close(); }

  bool host(uint16_t port = kPort);
  bool join(const std::string &address);
  void close(const std::string &reason = "");
  void update();
  void idle(MemoryBus &bus, uint64_t dots, int milliseconds);

  State state() const { return state_; }
  const std::string &friend_name() const { return name_; }
  const std::string &problem() const { return problem_; }
  bool bluetooth_ready() const { return listen_bt_ != platform::kNoSocket; }
  std::string take_event();
  static std::vector<std::string> addresses();
  static std::vector<std::string> bluetooth_addresses();

  void send(uint8_t out) override;
  bool receive(uint8_t &in) override;
  void service(MemoryBus &bus, uint64_t dots) override;

private:
  using Clock = std::chrono::steady_clock;

  void adopt(platform::Socket socket);
  void pump();
  void handle(uint8_t kind, uint8_t seq, uint8_t value);
  void answer(MemoryBus &bus, uint64_t dots);
  void put(uint8_t kind, uint8_t seq, uint8_t value);

  State state_ = State::Off;
  platform::Socket fd_ = platform::kNoSocket;
  platform::Socket listen_tcp_ = platform::kNoSocket;
  platform::Socket listen_bt_ = platform::kNoSocket;
  bool tcp_ = true;
  std::string name_, problem_, event_;
  std::vector<uint8_t> in_;
  Clock::time_point since_{};
  uint64_t pump_dots_ = 0;

  bool waiting_ = false;
  bool replied_ = false;
  uint8_t seq_ = 0;
  uint8_t reply_ = 0xFF;

  bool asked_ = false;
  uint8_t ask_seq_ = 0;
  uint8_t ask_value_ = 0xFF;
  uint64_t ask_dots_ = 0;

  uint64_t now_ = 0;
  uint64_t mark_ = 0;
  uint64_t gap_ = 0;
  uint64_t ask_gap_ = 0;
  Clock::time_point moved_{};
};
