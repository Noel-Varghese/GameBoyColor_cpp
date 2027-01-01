#pragma once
#include "../CORE/GameBoyColor.h"
#include "SerialPeer.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class CablePlug : public SerialPeer {
public:
  MemoryBus *other = nullptr;
  void send(uint8_t out) override { sent_ = out; }
  bool receive(uint8_t &in) override {
    in = other->link_clocked(sent_);
    return true;
  }

private:
  uint8_t sent_ = 0xFF;
};

class LinkedState {
public:
  static constexpr int kMaxSeats = 4;
  explicit LinkedState(GameBoyColor &first) : first_(first), seats_{&first} {}

  int count() const { return (int)seats_.size(); }
  bool linked() const { return count() > 1; }
  GameBoyColor &seat(int i) { return *seats_[(size_t)i]; }
  GameBoyColor &active() { return seat(active_); }
  int active_index() const { return active_; }

  bool add(const std::string &rom);
  bool load(int seat, const std::string &rom);
  bool remove(int seat);
  bool close();
  void reset();

  void select(int seat);
  void next() { select((active_ + 1) % count()); }
  void set_buttons(uint8_t mask);
  void set_speed(int percent);
  void set_volume(float v);

  void run_frame();
  uint64_t clock() const;

  void refresh_picture(int seat);
  const uint32_t *picture(int seat) const { return shown_[seat].data(); }
  std::string label(int seat);

private:
  void cable();
  CablePlug plugs_[kMaxSeats];
  std::string save_for(const std::string &rom, int seat);
  int slot_for(const std::string &rom, int seat);

  GameBoyColor &first_;
  std::vector<std::unique_ptr<GameBoyColor>> extra_;
  std::vector<GameBoyColor *> seats_;
  int active_ = 0;
  int speed_ = 100;
  float volume_ = 1.0f;
  uint64_t time_ = 0;
  uint64_t done_[kMaxSeats] = {};
  bool crashed_[kMaxSeats] = {};
  std::vector<uint32_t> shown_[kMaxSeats];
};
