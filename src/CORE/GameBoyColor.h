#pragma once
#include "../APU/APU.h"
#include "../CPU/CPU.h"
#include "../Cartridge/Cartridge.h"
#include "../CheatEngine/CheatManager.h"
#include "../JOYPAD/JOYPAD.h"
#include "../MODEL/Model.h"
#include "../Memory/MemoryBus.h"
#include "../PPU/PPU.h"
#include "../TIMER/timer.h"
#include <cstdint>
#include <string>

class SaveStore;
class StateStream;

struct GameBoyColor {
  static constexpr uint32_t kDotsPerFrame = 70224;

  GameBoyColor();
  GameBoyColor(const GameBoyColor &) = delete;
  GameBoyColor &operator=(const GameBoyColor &) = delete;

  bool force_dmg = false;
  bool model_forced = false;
  HwModel forced_model = HwModel::DMG;
  bool load_cheats = true;
  SaveStore *saves = nullptr;
  int save_slot = 1;

  bool load(const std::string &rom, const std::string &save_path = "");
  bool step();
  bool frame_done();
  uint64_t dots() const { return total_dots; }

  const std::string &rom_path() const { return rom_; }
  const std::string &state_path() const { return state_; }
  const ModelProfile &model() const { return *model_; }

  void advance(uint8_t clocks);
  void begin_speed_switch(bool cpuWillPause);
  void catch_up_dma(uint32_t halfDots);
  bool dma_blocks_sprites(uint32_t halfDots);
  void state(StateStream &s);
  void (*on_breakpoint)(GameBoyColor &) = nullptr;

  Cartridge cart;
  CheatManager cheats;
  CPU cpu{*this};
  MemoryBus bus{*this};
  PPU ppu{*this};
  Timer timer{*this};
  APU apu{*this};
  Joypad joypad{*this};

private:
  int sgb_header_ones();

  const ModelProfile *model_ = &ModelFind(HwModel::DMG);
  std::string rom_, state_;
  uint32_t frame_cycle = 0;
  uint32_t half_dot = 0;
  uint8_t speed_countdown = 0;
  uint8_t speed_freeze = 0;
  uint8_t dma_paid = 0;
  uint64_t total_dots = 0;     // every dot emulated so far
};
