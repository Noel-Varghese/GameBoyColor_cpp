#pragma once
#include "../LINK/SerialPeer.h"
#include <cstdint>
#include <string>

class Cartridge;
class CheatManager;
class StateStream;
struct GameBoyColor;
/*
  MemoryBus is the Game Boy's single 16-bit address space (0x0000 - 0xFFFF)
  Every Buyte the CPU and later the PPU, Timer, joypad etc reads or writes goes through here.
  The bus decides who owns that byte based on the address alone.
*/

class MemoryBus {
public:
  explicit MemoryBus(GameBoyColor &gb) : gb(gb) {}

  void init(Cartridge *cart, bool CGB);
  uint8_t read(uint16_t address);
  void write(uint16_t address, uint8_t value);

  void set_cheats(const CheatManager *cheats);
  void apply_ram_cheats();

  bool cgb_mode();
  void request_interrupt(uint8_t bit);
  void set_ly(uint8_t ly);
  void hdma_hblank();
  bool hdma_pending();
  void hdma_run();
  void hdma_halt();
  void hdma_wake();
  bool dma_active();
  int dma_position();
  bool DMA_blocks_OAM();
  bool DMA_blocks_sprites(uint32_t clocksAhead) const;
  uint8_t ppu_vram(uint16_t addr);
  uint8_t ppu_oam(uint8_t addr);

  const uint8_t *vram(int bank);
  const uint8_t *oam();
  void oam_bug(uint8_t kind);
  const uint8_t *bg_palette();
  const uint8_t *obj_palette();

  const std::string &serial_text();

  bool double_speed();
  void DMA_tick(uint8_t clock);
  void decay_data_bus(uint32_t halfDots);
  uint16_t serial_clock_bit();
  void set_serial_clock(bool high);
  void serial_edge();
  void plug(SerialPeer *other) { peer = other; }
  bool plugged() const { return peer != nullptr; }
  void serve_link(uint64_t dots) { peer->service(*this, dots); }
  bool link_listening() const { return (IO[0x02] & 0x81) == 0x80; }
  bool link_driving() const { return serial_active; }
  uint8_t link_clocked(uint8_t in);
  bool link_waiting() const { return peer && serial_active && serial_bits >= 8; }
  bool link_resume();
  bool speed_switch();
  void toggle_speed();
  void state(StateStream &s);

private:
  bool IO_unused(uint16_t a);
  uint8_t IO_read(uint16_t addr);
  void IO_write(uint16_t addr, uint8_t val);
  void OAM_dma(uint8_t high);
  uint8_t ROM_read(uint16_t a);
  uint8_t DMA_read(uint16_t a);
  bool DMA_owns(uint16_t a) const;
  int bus_of(uint16_t a) const;
  void drive_data_bus(uint16_t a, uint8_t v);
  void store(uint16_t a, uint8_t v);
  uint8_t load(uint16_t a);
  uint8_t read_oam(uint8_t a) const;
  void write_oam(uint8_t a, uint8_t v);
  void serial_finish(uint8_t in);
  void serial_strt();

  GameBoyColor &gb;

  Cartridge *cart = nullptr;
  const CheatManager* cheatList = nullptr;
  bool CGB_mode = false;
  bool hw_CGB = false;

  uint8_t VRAM [2][0x2000]{}; //8000 - 9FFF
  uint8_t EXTERNAL_RAM[0x2000]{}; //A000 - BFFF
  uint8_t WRAM[8][0x2000]{}; //C000 - DFFF
  /*
    Game Boy Color has 2 VRAM and 8 working RAMs primarly to overcome the 8-bit CPU's 16-bit addressing limiter
  */
  uint8_t OAM[0xA0]{}; //FE00-FE9F
  uint8_t IO[0x80]{}; //FF00-FF7F
  uint8_t HRAM[0x7F]{}; //FF80 - FFFE
  uint8_t IE_REGISTER = 0; //FFFF
  /*
    Game Boy Color has two major visuals
    1.Backgrounds and window tiles
    2.sprites(characters, objects etc etc)
  */
  uint8_t BG_pallete[64]{};//for background and window tiles
  /*
    GBC supports
    ->8 bg palletes
    ->4 color panels
    ->2 bytes per color
    hence, 8*4*2 = 64 elements
  */
  uint8_t OBJECT_pallete[64]{};//for sprites and objects

  int VRAM_BANK = 0;//stores which bank is currently selected
  int WRAM_BANK = 1;//stores which bank is currently selected

  static constexpr uint8_t kDmaIdle = 0xA1;
  uint8_t DMA_dest = kDmaIdle;
  uint16_t DMA_src = 0;
  uint8_t DMA_clk_acc = 0;
  bool DMA_restarting = false;
  bool serial_active = false;
  bool serial_clock = false;
  int serial_bits = 0;
  SerialPeer *peer = nullptr;

  //h-blank direct memory access
  uint16_t hdma_source = 0;//stores where the data should be copied FROM
  uint16_t hdma_destination = 0;//stores where the data should be copied TO
  uint8_t hdma_remains = 0;//tracks how many blocks are left to transfer
  bool hdma_IsActive = false;//checks if transfer is active or not  (HBlank mode)
  bool hdma_copying = false;
  bool hdma_allowOnWake = false;
  bool hdma_running = false;
  uint8_t data_bus = 0xFF;
  uint8_t data_bus_hold = 0;
  uint16_t hdma_conflict = 0xFFFF;
  uint16_t dma_vram_addr = 0;
  bool dma_vram_conflict = false;
  uint8_t EXTRA_OAM[0x60]{};

  //helps communicate serial output from the emulator
  //basically used for the Blargg test
  std::string serial_log{};
  std::string serial_line{};
  uint8_t SerialSent = 0;
};
