#include "CORE/GameBoyColor.h"
#include "LINK/LinkedState.h"
#include "LINK/NetLink.h"
#include "Log/logger.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {
constexpr size_t kHeard = 804;
float heard[kHeard][2];
size_t heardCount = 0;
bool hit = false;

bool audible() {
  const size_t n = heardCount < kHeard ? heardCount : kHeard;
  for (size_t i = 1; i < n; i++)
    if (std::fabs(heard[i][0] - heard[0][0]) > 1e-4f || std::fabs(heard[i][1] - heard[0][1]) > 1e-4f)
      return true;
  return false;
}

void report_pair(GameBoyColor &a, GameBoyColor &b) {
  std::printf("pair %d %d %d %d %d %d\n", a.bus.read(0xFF80), a.bus.read(0xFF81), a.bus.read(0xFF82),
              b.bus.read(0xFF80), b.bus.read(0xFF81), b.bus.read(0xFF82));
}

int cable_pair(GameBoyColor &first, const std::string &other, double limit) {
  LinkedState linked(first);
  if (!linked.add(other))
    return 5;
  for (double dots = 0; dots < limit; dots += GameBoyColor::kDotsPerFrame)
    linked.run_frame();
  report_pair(first, linked.seat(1));
  return 0;
}

int network_pair(GameBoyColor &first, const std::string &other, double limit) {
  static GameBoyColor second;
  second.model_forced = true;
  second.forced_model = first.forced_model;
  second.load_cheats = false;
  second.cart.DisableSaves(true);
  second.apu.set_headless(true);
  if (!second.load(other))
    return 5;
  static NetLink host, guest;
  const uint16_t port = (uint16_t)(20000 + getpid() % 30000);
  if (!host.host(port) || !guest.join("127.0.0.1:" + std::to_string(port)))
    return 6;
  for (int i = 0; i < 2000; i++) {
    host.update();
    guest.update();
    if (host.state() == NetLink::State::Connected && guest.state() == NetLink::State::Connected)
      break;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  if (host.state() != NetLink::State::Connected)
    return 6;
  first.bus.plug(&host);
  second.bus.plug(&guest);
  while (first.dots() < (uint64_t)limit) {
    GameBoyColor &behind = first.dots() <= second.dots() ? first : second;
    const uint64_t before = behind.dots();
    if (!behind.step())
      return 7;
    if (behind.dots() == before && !(&behind == &first ? second : first).step())
      return 7;
  }
  report_pair(first, second);
  return 0;
}
}

bool APU::open_stream() { return false; }
uint32_t APU::base_rate() { return kSampleRate; }
int APU::target_queue_bytes() { return 0; }
void APU::flush_audio() {}
void APU::emit_sample() {
  float *slot = heard[heardCount++ % kHeard];
  slot[0] = sum_lft / (float)sample_cycles;
  slot[1] = sum_rght / (float)sample_cycles;
  sum_lft = sum_rght = 0.f;
  sample_cycles = 0;
}
void APU::set_headless(bool on) { headless = on; }
void APU::use_speaker(bool) {}
void APU::shutdown() {}
void APU::set_volume(float) {}
void APU::rebuffer() {}
void APU::set_speed(int) {}
void APU::discard() {}

int main(int argc, char **argv) {
  std::string rom, model = "cgb", stop = "bp", press, other, wire = "cable";
  double limit = 4194304.0 * 120;
  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    if (a == "--model" && i + 1 < argc)
      model = argv[++i];
    else if (a == "--dots" && i + 1 < argc)
      limit = std::atof(argv[++i]);
    else if (a == "--stop" && i + 1 < argc)
      stop = argv[++i];
    else if (a == "--press" && i + 1 < argc)
      press = argv[++i];
    else if (a == "--pair" && i + 1 < argc)
      other = argv[++i];
    else if (a == "--wire" && i + 1 < argc)
      wire = argv[++i];
    else
      rom = a;
  }
  TLogger::getInstance()->setLogLevel(ELogLevel::NONE);

  static GameBoyColor gb;
  HwModel forced;
  if (!ModelParse(model, forced))
    return 4;
  gb.model_forced = true;
  gb.forced_model = forced;
  gb.load_cheats = false;
  gb.cart.DisableSaves(true);
  gb.apu.set_headless(true);
  if (stop == "bp")
    gb.on_breakpoint = [](GameBoyColor &) { hit = true; };
  if (!gb.load(rom))
    return 5;
  if (!other.empty())
    return wire == "net" ? network_pair(gb, other, limit) : cable_pair(gb, other, limit);

  struct Press {
    uint64_t at;
    int mask;
  };
  std::vector<Press> presses;
  for (const char *p = press.c_str(); p && *p;) {
    const double seconds = std::atof(p);
    p = std::strchr(p, ':');
    if (!p)
      break;
    presses.push_back({(uint64_t)(seconds * 4194304.0), (int)std::strtol(p + 1, nullptr, 0)});
    p = std::strchr(p, ',');
    if (p)
      p++;
  }

  std::vector<uint32_t> frame(160 * 144, 0xFFFFFFFF);
  const char *why = "time";
  size_t next = 0;
  int framesLeft = -1;
  while (gb.dots() < (uint64_t)limit) {
    while (next < presses.size() && gb.dots() >= presses[next].at)
      gb.joypad.set((uint8_t)presses[next++].mask);
    if (!gb.step() || (stop == "ill" && gb.cpu.is_locked())) {
      why = "ill";
      break;
    }
    if (gb.frame_done()) {
      std::memcpy(frame.data(), gb.ppu.FrameBuffer(), frame.size() * sizeof(uint32_t));
      if (framesLeft > 0 && --framesLeft == 0)
        break;
    }
    if (hit && framesLeft < 0) {
      why = "bp";
      framesLeft = 1;
    }
  }

  const CPU_registers &r = gb.cpu.regs();
  std::printf("%s %d %d %d %d %d %d %d %d %d %d\n", why, r.B, r.C, r.D, r.E, r.H, r.L,
              gb.bus.read(0xFF80), gb.bus.read(0xFF81), gb.bus.read(0xFF82), (int)audible());
  for (uint32_t px : frame) {
    std::putchar((px >> 16) & 255);
    std::putchar((px >> 8) & 255);
    std::putchar(px & 255);
  }
  return 0;
}
