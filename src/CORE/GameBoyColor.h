//Instead of owning, independent hardware the struct enables or helps me create multiple instances of the game boy 
//allows multiple LearnBoy instances to exist independently
#pragma once
#include "../APU/APU.h"//audio
#include "../CPU/CPU.h"//processor
#include "../Cartridge/Cartridge.h"//The ROMS
#include "../CheatEngine/CheatManager.h"//Cheats
#include "../JOYPAD/JOYPAD.h"//control
#include "../MODEL/Model.h"//Hardware model profiles
#include "../Memory/MemoryBus.h"//MemoryBus
#include "../PPU/PPU.h"//Picture processing unit
#include "../TIMER/timer.h"//Hardware time
#include <cstdint>
#include <string>

//forward declarations
//tells the compiler that these classes exist but their definitions exists elsewhere
class SaveStore;
class StateStream;

struct GameBoyColor {
/*
Standard Gameboy timing 456 * 154 = 70224
    where 456 is dots per scanline
    154 is scanlines per frames
*/
  static constexpr uint32_t kDotsPerFrame = 70224;//frame timing constant

  GameBoyColor();
//explicitly disabled copying
  GameBoyColor(const GameBoyColor &) = delete;
/*
disables copying, done so that the instances are indpendent, 
preventing refrence problems and ownership
*/
  GameBoyColor &operator=(const GameBoyColor &) = delete;

//configuration variables
  bool force_dmg = false;//forces emu to use DMG hardware
  bool model_forced = false;//Indicates that a model selection override is active
  HwModel forced_model = HwModel::DMG;
  bool load_cheats = true;
  SaveStore *saves = nullptr;
  int save_slot = 1;

  bool load(const std::string &rom, const std::string &save_path = "");
  void unload();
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
