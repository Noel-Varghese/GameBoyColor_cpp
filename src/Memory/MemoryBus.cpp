#include "../Cartridge/Cartridge.h"
#include "../Log/logger.h"
#include "../JOYPAD/JOYPAD.h"
#include "../PPU/PPU.h"
#include "../APU/APU.h"
#include "../TIMER/timer.h"
#include "../MODEL/Model.h"
#include "../STATE/StateStream.h"
#include "../CheatEngine/CheatManager.h"
#include "../CPU/CPU.h"
#include "../HEART/heart.h"
#include "MemoryBus.h"
#include "../CORE/GameBoyColor.h"
#include <cstdint>
#include <cstring>
#include <string>

/*
Start	End	Description	                      Notes
0000	3FFF	16 KiB ROM bank 00	              From cartridge, usually a fixed bank
4000	7FFF	16 KiB ROM Bank 01–NN 	              From cartridge, switchable bank via mapper (if any)
8000	9FFF	8 KiB Video RAM (VRAM)	              In CGB mode, switchable bank 0/1
A000	BFFF	8 KiB External RAM	              From cartridge, switchable bank if any
C000	CFFF	4 KiB Work RAM (WRAM)	
D000	DFFF	4 KiB Work RAM (WRAM)	              In CGB mode, switchable bank 1–7
E000	FDFF	Echo RAM (mirror of C000–DDFF)	      Nintendo says use of this area is prohibited.
FE00	FE9F	Object attribute memory (OAM)	
FEA0	FEFF	Not Usable	                      Nintendo says use of this area is prohibited.
FF00	FF7F	I/O Registers	
FF80	FFFE	High RAM (HRAM)	
FFFF	FFFF	Interrupt Enable register (IE)	
*/


struct IODefault{
  uint8_t offset;
  uint8_t val;
};

static const IODefault PowerUp[] = {//default IO registers
  {0x00, 0xCF}, {0x01, 0x00}, {0x04, 0xAB}, {0x05, 0x00}, {0x06, 0x00}, {0x07, 0xF8}, {0x0F, 0xE1},
  {0x10, 0x80}, {0x11, 0xBF}, {0x12, 0xF3}, {0x13, 0xFF}, {0x14, 0xBF},
  {0x16, 0x3F}, {0x17, 0x00}, {0x18, 0xFF}, {0x19, 0xBF},
  {0x1A, 0x7F}, {0x1B, 0xFF}, {0x1C, 0x9F}, {0x1D, 0xFF}, {0x1E, 0xBF},
  {0x20, 0xFF}, {0x21, 0x00}, {0x22, 0x00}, {0x23, 0xBF},
  {0x24, 0x77}, {0x25, 0xF3}, {0x26, 0xF1},
  {0x40, 0x91}, {0x41, 0x85}, {0x42, 0x00}, {0x43, 0x00}, {0x44, 0x00}, {0x45, 0x00},
  {0x46, 0xFF}, {0x47, 0xFC}, {0x48, 0xFF}, {0x49, 0xFF}, {0x4A, 0x00}, {0x4B, 0x00},
};

static const IODefault PowerUpCGB[]={
  {0x02, 0x7F}, {0x4D, 0x00}, {0x68, 0xC8}, {0x6A, 0xD0}, {0x6C, 0x00}, {0x70, 0x00},
};

void MemoryBus::init(Cartridge* c, bool CGB){
  cart = c;
  CGB_mode = CGB;
  hw_CGB = gb.model().CGB_Hardware;
  memset(VRAM, 0, sizeof(VRAM));
  memset(EXTERNAL_RAM, 0, sizeof(EXTERNAL_RAM));
  memset(WRAM, 0, sizeof(WRAM));
  memset(OAM, 0, sizeof(OAM));
  memset(IO, 0, sizeof(IO));
  memset(HRAM, 0, sizeof(HRAM));
  IE_REGISTER = 0;
  VRAM_BANK = 0;
  WRAM_BANK = 1;
  hdma_source = 0;
  hdma_destination = 0;
  hdma_remains = 0;
  hdma_IsActive = false;
  hdma_copying = false;
  hdma_allowOnWake = false;
  hdma_running = false;
  data_bus = 0xFF;
  data_bus_hold = 0;
  hdma_conflict = 0xFFFF;
  dma_vram_addr = 0;
  dma_vram_conflict = false;
  memset(EXTRA_OAM, 0, sizeof(EXTRA_OAM));
  DMA_dest = kDmaIdle;
  DMA_src = 0;
  DMA_clk_acc = 0;
  DMA_restarting = false;
  serial_active = false;
  serial_bits = 0;
  serial_log.clear();
  serial_line.clear();
  //initializer
  {
    uint16_t at = 0x0010;
    for (uint8_t b : c->Nintendo_Logo())
      for (int nib : {b >> 4, b & 0x0F}) {
        uint8_t row = 0;
        for (int i = 0; i < 4; i++)
          if (nib & (1 << i))
            row |= (uint8_t)(3 << (2 * i));
        VRAM[0][at] = VRAM[0][at + 2] = row;
        at += 4;
      }
    for (uint8_t v : {0x3C, 0x42, 0xB9, 0xA5, 0xB9, 0xA5, 0x42, 0x3C}) {
      VRAM[0][at] = v;
      at += 2;
    }
    for (int i = 0; i < 12; i++) {
      VRAM[0][0x1904 + i] = (uint8_t)(1 + i);
      VRAM[0][0x1924 + i] = (uint8_t)(13 + i);
    }
    VRAM[0][0x1910] = 0x19;
  }
  for(const IODefault& d : PowerUp) IO[d.offset] = d.val;
  IO[0x02] = 0x7E;
  if(CGB_mode){
    for(const IODefault& d : PowerUpCGB) IO[d.offset] = d.val;
  }
  if (hw_CGB) {
    for (int i = 0; i < 64; i += 2) {
      BG_pallete[i] = OBJECT_pallete[i] = 0xFF;
      BG_pallete[i+1] = OBJECT_pallete[i + 1] = 0x7F;
    }
    IO[0x68] = 0xC8;
    IO[0x6A] = 0xD0;
    IO[0x75] = 0x8F;
    if (!CGB_mode) {
      static const uint8_t kCompatPalette[8] = {0xFF, 0x7F, 0xEF, 0x1B, 0x80, 0x61, 0x00, 0x00}; 
      static const uint8_t kCompatObj[8] = {0xFF, 0x7F, 0x1F, 0x42, 0xF2, 0x1C, 0x00, 0x00};
      memcpy(BG_pallete, kCompatPalette, 8); 
      memcpy(OBJECT_pallete, kCompatObj, 8);
      memcpy(OBJECT_pallete + 8, kCompatObj, 8);
      IO[0x6C] = 0x01;
    }
  }
}

bool MemoryBus::cgb_mode(){ return CGB_mode; }

void MemoryBus::request_interrupt(uint8_t bit){
  IO[0x0f] |= (uint8_t)(1u << (bit & 0x07));
}

void MemoryBus::set_ly(uint8_t ly) { IO[0x44] = ly; }

bool MemoryBus::IO_unused(uint16_t a) {
  if (a == 0xFF03 || (a >= 0xFF08 && a <= 0xFF0E) || a == 0xFF4E)
    return true;
  if (!CGB_mode)
    return a >= 0xFF4C && a != 0xFF50 && !(hw_CGB && (a == 0xFF4F || (a >= 0xFF68 && a <= 0xFF6C) || (a >= 0xFF72 && a <= 0xFF73) || (a >= 0xFF75 && a <= 0xFF77)));
  return (a >= 0xFF57 && a <= 0xFF67) || (a >= 0xFF6D && a <= 0xFF6F) || a == 0xFF71 || (a >= 0xFF78 && a <= 0xFF7F);
}

uint8_t MemoryBus::IO_read(uint16_t addr) {
  if (IO_unused(addr))
    return 0xFF;
  if ((addr >= 0xFF10 && addr <= 0xFF3F) ||
      (hw_CGB && (addr == 0xFF76 || addr == 0xFF77)))
    return gb.apu.read(addr); // reads and manages the audio
  if(addr >= 0xFF40 && addr <= 0xFF4B && addr != 0xFF46)return gb.ppu.read(addr);
  switch(addr){
  case 0xFF00: return gb.joypad.read();
  case 0xFF02:
    return (uint8_t)(IO[0x02] | (CGB_mode ? 0x7C : 0x7E));
  case 0xFF04: case 0xFF05: case 0xFF06: case 0xFF07: return gb.timer.read(addr);//TIMA/TMA/DIV/TAC live in timer
  case 0xFF0F:
    return (uint8_t)(0xE0 | IO[0x0F]);
  case 0xFF50:return 0xFF;
  case 0xFF41: return (uint8_t)(0x80 | IO[0x41]);
  }
  if (hw_CGB) {
    switch(addr){ 
    case 0xFF4F: return (uint8_t)(0xFE | VRAM_BANK); 
    case 0xFF68: return (uint8_t)(0x40 | IO[0x68]); 
    case 0xFF69: return CGB_mode && !gb.ppu.palettes_blocked() ? BG_pallete[IO[0x68] & 0x3F] : 0xFF;
    case 0xFF6A: return (uint8_t)(0x40 | IO[0x6A]); 
    case 0xFF6B: return CGB_mode && !gb.ppu.palettes_blocked() ? OBJECT_pallete[IO[0x6A] & 0x3F] : 0xFF;
    case 0xFF6C: return (uint8_t)(0xFE | (IO[0x6C] & 0x01)); 
    case 0xFF75: return (uint8_t)(0x8F | (IO[0x75] & 0x70));
    }
  }
  if(!CGB_mode){
    if(addr == 0xFF4C || addr == 0xFF4D || addr == 0xFF4F || (addr >= 0xFF51 && addr <= 0xFF55) || (addr>= 0xFF68 && addr <= 0xFF6C) || addr == 0xFF70) return 0xFF;
    return IO[addr - 0xFF00];
  }
  switch(addr){
  case 0xFF4C: return 0xFF;
  case 0xFF4D: return (uint8_t)(0x7E | (IO[0x4D] & 0x81));
  case 0xFF4F: return (uint8_t)(0xFE | VRAM_BANK);
  case 0xFF51: case 0xFF52: case 0xFF53: case 0xFF54: return 0xFF;
  case 0xFF55:
    return (uint8_t)(((hdma_IsActive || hdma_copying) ? 0 : 0x80) | ((hdma_remains - 1) & 0x7F));
  case 0xFF68: return (uint8_t)(0x40 | IO[0x68]);
  case 0xFF69: return BG_pallete[IO[0x68] & 0x3F];
  case 0xFF6A: return (uint8_t)(0x40 | IO[0x6A]);
  case 0xFF6B: return OBJECT_pallete[IO[0x6A] & 0x3F];
  case 0xFF6C: return (uint8_t)(0xFE | (IO[0x6C] & 0x01));
  case 0xFF70: return (uint8_t)(0xF8 | (IO[0x70] & 0x07));
  }
  return IO[addr - 0xFF00];
}

/*OAM::Object attribute memory
  A Game Boy has 160 bytes of OAM
 */
void MemoryBus::OAM_dma(uint8_t high){//DMA::Direct memory access....this stores sprite information

  DMA_restarting = DMA_dest != kDmaIdle && DMA_dest != 0xA0;
  DMA_clk_acc = 2;
  DMA_dest = 0xFF;
  DMA_src = (uint16_t)(high << 8);
}

uint8_t MemoryBus::ROM_read(uint16_t a) {
  if (!cart)
    return 0xFF;
  const uint8_t v = cart->read(a);
  return cheatList ? cheatList->patchRom(a, v) : v;
}

uint8_t MemoryBus::DMA_read(uint16_t a) {
  switch (a >> 12) {
  case 0x0:
  case 0x1:
  case 0x2:
  case 0x3:
  case 0x4:
  case 0x5:
  case 0x6:
  case 0x7:
    return ROM_read(a);
  case 0x8:
  case 0x9:
    return VRAM[VRAM_BANK][a & 0x1FFF];
  case 0xA:
  case 0xB:
    return cart ? cart->read_ram(a) : 0xFF;
  case 0xC:
    return WRAM[0][a & 0x0FFF];
  default: return WRAM[WRAM_BANK][a & 0x0FFF];
  }
}

void MemoryBus::DMA_tick(uint8_t clock) {
  if (DMA_dest == kDmaIdle || gb.cpu.is_halted())
    return;
  unsigned cycles = DMA_clk_acc + clock;
  while (cycles >= 4) {
    cycles -= 4;
    if (DMA_dest >= 0xA0) {
      DMA_dest++;
      gb.ppu.dmaChanged(true);
      break;
    }
    uint16_t from = DMA_src;
    if (from >= 0xE000)
      from = (uint16_t)(from & ~0x2000);
    OAM[DMA_dest++] = (hw_CGB && DMA_src >= 0xE000) ? 0xFF : DMA_read(from);
    DMA_src++;
    dma_vram_conflict = false;
  }
  DMA_clk_acc = (uint8_t)cycles;
}

uint8_t MemoryBus::read_oam(uint8_t a) const {
  if (a < 0xA0)
    return OAM[a];
  const HwModel id = gb.model().id;
  if (!hw_CGB)
    return 0x00;
  if (id == HwModel::CGBE)
    return (uint8_t)((a & 0xF0) | (a >> 4));
  if (id == HwModel::CGBD) {
    if (a >= 0xC0)
      a |= 0xF0;
  } else {
    a &= (uint8_t)~0x18;
  }
  return EXTRA_OAM[a - 0xA0];
}

void MemoryBus::write_oam(uint8_t a, uint8_t v) {
  if (a < 0xA0) {
    OAM[a] = v;
    return;
  }
  const HwModel id = gb.model().id;
  if (!hw_CGB || id == HwModel::CGBE)
    return;
  if (id == HwModel::CGBD) {
    if (a >= 0xC0)
      a |= 0xF0;
  } else {
    a &= (uint8_t)~0x18;
  }
  EXTRA_OAM[a - 0xA0] = v;
}

uint8_t MemoryBus::ppu_oam(uint8_t addr) {
  if (DMA_dest > 0 && DMA_dest <= 0xA0) {
    if (hdma_running)
      return read_oam((uint8_t)((hdma_source & ~1) | (addr & 1)));
    if (DMA_dest != 0xA0)
      return OAM[(DMA_dest & ~1) | (addr & 1)];
  }
  return read_oam(addr);
}

uint8_t MemoryBus::ppu_vram(uint16_t addr) {
  if (hdma_running) {
    hdma_conflict = addr;
    return 0;
  }
  if (DMA_dest > 0 && DMA_dest <= 0xA0 && (DMA_src & 0xE000) == 0x8000) {
    const bool idle = gb.cpu.is_halted();
    const int offset = idle ? 0 : 1;
    if (hw_CGB) {
      if (dma_vram_conflict) {
        addr = (uint16_t)((dma_vram_addr & 0x1FFF) | (addr & 0x2000));
      } else if (DMA_clk_acc && !idle) {
        addr = (uint16_t)((addr & 0x2000) | ((DMA_src - offset) & 0x1FFF));
      } else {
        addr &= (uint16_t)(0x2000 | ((DMA_src - offset) & 0x1FFF));
        dma_vram_addr = addr;
        dma_vram_conflict = !idle;
      }
    } else {
      addr |= (uint16_t)((DMA_src - offset) & 0x1FFF);
    }
    const int slot = DMA_dest - offset;
    if (slot >= 0 && slot < 0xA0)
      OAM[slot] = VRAM[VRAM_BANK][addr & 0x1FFF];
  }
  return VRAM[(addr >> 13) & 1][addr & 0x1FFF];
}

bool MemoryBus::DMA_blocks_sprites(uint32_t clocksAhead) const {
  if (DMA_dest == kDmaIdle)
    return false;
  uint8_t at = DMA_dest;
  for (uint32_t steps = (DMA_clk_acc + clocksAhead) / 4; steps && at != kDmaIdle; steps--)
    at++;
  return at != kDmaIdle && (DMA_restarting || (at != 0 && at != 0xFF));
}

bool MemoryBus::dma_active() { return DMA_dest != kDmaIdle; }
int MemoryBus::dma_position() { return DMA_dest == kDmaIdle ? -1 : DMA_dest; }
bool MemoryBus::DMA_blocks_OAM() {
  return DMA_dest != kDmaIdle && (DMA_dest != 0 || DMA_restarting);
}

/*
  HDMA :: H-Blank Direct Memory Access
  The game boy color LCD draws the screen one horizontal scanline @ a time
  after drawing a scanline, the PPU enters a short period called H-Blank(Horizontal Blank)
*/

void MemoryBus::hdma_hblank(){
  if (hdma_IsActive && !gb.cpu.is_halted())
    hdma_copying = true;
}

bool MemoryBus::hdma_pending() { return hdma_copying; }

void MemoryBus::hdma_halt() { hdma_allowOnWake = gb.ppu.statMode() != 0; }

void MemoryBus::hdma_wake() {
  if (hdma_IsActive && gb.ppu.statMode() == 0 && hdma_allowOnWake)
    hdma_copying = true;
}

void MemoryBus::hdma_run() {
  const bool fast = double_speed();
  const uint8_t step = fast ? 4 : 2;
  hdma_conflict = 0xFFFF;
  const int bank = VRAM_BANK;
  hdma_running = true;
  gb.advance(step);
  while (hdma_copying) {
    uint8_t byte = data_bus;
    hdma_conflict = 0xFFFF;
    if (hdma_source < 0x8000 || (hdma_source >= 0xA000 && hdma_source < 0xE000))
      byte = read(hdma_source);
    if (dma_active() && (DMA_clk_acc == 2 || fast))
      write_oam((uint8_t)hdma_source, byte);
    hdma_source++;
    gb.advance(step);
    if (hdma_conflict == 0xFFFF) {
      const uint16_t at = hdma_destination & 0x1FFF;
      VRAM[bank][at] = byte;
      if (!gb.ppu.VRAM_writable())
        VRAM[bank ^ 1][at] = byte;
    } else if (gb.model().id == HwModel::CGBE || fast) {
      const uint16_t at = hdma_destination & hdma_conflict & 0x1FFF;
      VRAM[bank][at] = byte;
      if (!gb.ppu.VRAM_writable())
        VRAM[bank ^ 1][at] = byte;
    }
    hdma_destination++;
    if ((hdma_destination & 0x0F) == 0) {
      if (--hdma_remains == 0 || hdma_destination == 0) {
        hdma_copying = false;
        hdma_IsActive = false;
      } else if (hdma_IsActive) {
        hdma_copying = false;
      }
    }
  }
  hdma_running = false;
  if (!fast)
    gb.advance(2);
}


uint16_t MemoryBus::serial_clock_bit() {
  return (CGB_mode && (IO[0x02] & 0x02)) ? 0x0004 : 0x0080;
}

void MemoryBus::set_serial_clock(bool high) { serial_clock = high; }

void MemoryBus::serial_finish(uint8_t in) {
  char c = (char)SerialSent;
  serial_log += c;
  if (c == '\n') {
    Log_INFO("serial: " + serial_line);
    serial_line.clear();
  } else {
    serial_line += c;
  }
  IO[0x01] = in;
  IO[0x02] = (uint8_t)(IO[0x02] & ~0x80);
  serial_active = false;
  request_interrupt(3);
}

void MemoryBus::serial_edge() {
  serial_clock = !serial_clock;
  if (serial_clock || !serial_active)
    return;
  if (serial_bits < 8) {
    IO[0x01] = (uint8_t)((IO[0x01] << 1) | 1);
    if (++serial_bits < 8)
      return;
  }
  if (peer)
    link_resume();
  else
    serial_finish(IO[0x01]);
}

bool MemoryBus::link_resume() {
  uint8_t in = IO[0x01];
  if (!peer->receive(in))
    return false;
  serial_finish(in);
  return true;
}

uint8_t MemoryBus::link_clocked(uint8_t in) {
  if (!link_listening())
    return 0xFF;
  const uint8_t out = IO[0x01];
  IO[0x01] = in;
  IO[0x02] = (uint8_t)(IO[0x02] & ~0x80);
  request_interrupt(3);
  return out;
}

void MemoryBus::serial_strt() {
  serial_active = true;
  serial_bits = 0;
  SerialSent = IO[0x01];
  if (peer)
    peer->send(SerialSent);
}

void MemoryBus::IO_write(uint16_t addr, uint8_t val) {
  if (addr >= 0xFF10 && addr <= 0xFF3F) {
    gb.apu.write(addr, val);
    return;
  }
  if (addr >= 0xFF40 && addr <= 0xFF4B && addr != 0xFF46) {
    gb.ppu.write(addr, val);
    return;
  }
  switch(addr){
    //FF00 is the joypad register
  case 0xFF00://special DMG registers
    gb.joypad.write(val);
    return;
  case 0xFF02://serial control register
    serial_bits = 0;
    if (serial_clock)
      serial_edge();
    IO[0x02] = val;
    if((val & 0x81) == 0x81) serial_strt();
    else serial_active = false;
    return;
  case 0xFF04:case 0xFF05:case 0xFF06: case 0xFF07://divider register
    gb.timer.write(addr, val);
    return;
  case 0xFF0F://interrupt flag register
    IO[0x0F] = (uint8_t)(val & 0x1F);
    return;
  case 0xFF41://LCD STAT
    IO[0x41] = (uint8_t)((IO[0x41] & 0x07) | (val & 0x78));
    return;
  case 0xFF44:
    return;
  case 0xFF46://starts the OAM_dma
    IO[0x46] = val;
    OAM_dma(val);
    gb.ppu.dmaChanged(false);
    return;
  case 0xFF50:
    IO[0x50] = val;
    return;
  }
  if (hw_CGB) {
    switch(addr){
    case 0xFF4F: VRAM_BANK = val & 0x01; return;
    case 0xFF68: IO[0x68] = (uint8_t)(val & 0xBF); return; 
    case 0xFF69: { if(!CGB_mode) return; uint8_t i = IO[0x68] & 0x3F; if(!gb.ppu.palettes_blocked()) BG_pallete[i] = val; if(IO[0x68] & 0x80) IO[0x68] = (uint8_t)(0x80 | ((i + 1) & 0x3F)); return; }
    case 0xFF6A: IO[0x6A] = (uint8_t)(val & 0xBF); return; 
    case 0xFF6B: { if(!CGB_mode) return; uint8_t i = IO[0x6A] & 0x3F; if(!gb.ppu.palettes_blocked()) OBJECT_pallete[i] = val; if(IO[0x6A] & 0x80) IO[0x6A] = (uint8_t)(0x80 | ((i + 1) & 0x3F)); return; }
    case 0xFF75: IO[0x75] = (uint8_t)(val & 0x70); return;
    }
  }
  if(!CGB_mode){
    if(addr == 0xFF4C || addr == 0xFF4D || addr == 0xFF4F || (addr >= 0xFF51 && addr <= 0xFF55) || (addr >= 0xFF68 && addr <= 0xFF6C) || addr == 0xFF70) return;
    IO[addr - 0xFF00] = val;
    return;
  }
  switch(addr){
  case 0xFF4C: return;
  case 0xFF4D: IO[0x4D] = (uint8_t)((IO[0x4D] & 0x80) | (val & 0x01)); return;
  case 0xFF4F:
    VRAM_BANK = val & 0x01;
    return;
  case 0xFF51:
    hdma_source = (uint16_t)((hdma_source & 0x00F0) | (val << 8));
    if (hdma_source >= 0xE000)
      hdma_source |= 0xF000;
    return;
  case 0xFF52:
    hdma_source = (uint16_t)((hdma_source & 0xFF00) | (val & 0xF0));
    return;
  case 0xFF53:
    hdma_destination = (uint16_t)((hdma_destination & 0x00FF) | (val << 8));
    return;
  case 0xFF54:
    hdma_destination = (uint16_t)((hdma_destination & 0xFF00) | (val & 0xF0));
    return;
  case 0xFF55:
    hdma_remains = (uint8_t)((val & 0x7F) + 1);
    if (!(val & 0x80) && hdma_IsActive) {
      hdma_IsActive = false;
      return;
    }
    hdma_copying = !(val & 0x80);
    hdma_IsActive = (val & 0x80) != 0;
    if (hdma_IsActive && gb.ppu.statMode() == 0 && !gb.ppu.atLineStartEdge())
      hdma_copying = true;
    return;
  case 0xFF68: IO[0x68] = (uint8_t)(val & 0xBF); return;
  case 0xFF69: {
    uint8_t idx = IO[0x68] & 0x3F;
    BG_pallete[idx] = val;
    if(IO[0x68] & 0x80) IO[0x68] = (uint8_t)(0x80 | ((idx + 1) & 0x3F));
    return;
  }
  case 0xFF6A: IO[0x6A] = (uint8_t)(val & 0xBF); return;
  case 0xFF6B: {
    uint8_t idx = IO[0x6A] & 0x3F;
    OBJECT_pallete[idx] = val;
    if(IO[0x6A] & 0x80) IO[0x6A] = (uint8_t)(0x80 | ((idx + 1) & 0x3F));
    return;
  }
  case 0xFF6C:
    IO[0x6C] = (uint8_t)(val & 0x01);
    return;
  case 0xFF70:
    IO[0x70] = (uint8_t)(val & 0x07);
    WRAM_BANK = (val & 0x07) ? (val & 0x07) : 1;
    return;
  }
  IO[addr - 0xFF00] = val;
}

int MemoryBus::bus_of(uint16_t a) const {
  if (a < 0x8000)
    return 0;
  if (a < 0xA000)
    return 2;
  if (a < 0xC000)
    return 0;
  return hw_CGB ? 1 : 0;
}

bool MemoryBus::DMA_owns(uint16_t a) const {
  if (DMA_dest == kDmaIdle || a >= 0xFE00 || hdma_running)
    return false;
  if (DMA_dest == 0xFF || DMA_dest == 0x00)
    return false;
  if (hw_CGB) {
    if (a >= 0xC000)
      return bus_of(DMA_src) != 2;
    if (DMA_src >= 0xE000)
      return bus_of(a) != 2;
  }
  return bus_of(a) == bus_of(DMA_src);
}

void MemoryBus::drive_data_bus(uint16_t a, uint8_t v) {
  if (bus_of(a) == 0 && a < 0xFF00) {
    data_bus = v;
    data_bus_hold = 12;
  }
}

void MemoryBus::decay_data_bus(uint32_t halfDots) {
  if (!data_bus_hold)
    return;
  if (data_bus_hold <= halfDots) {
    data_bus_hold = 0;
    data_bus = 0xFF;
  } else {
    data_bus_hold = (uint8_t)(data_bus_hold - halfDots);
  }
}

uint8_t MemoryBus::read(uint16_t address){
  if (DMA_owns(address)) {
    const uint16_t from = (uint16_t)(DMA_src - 1);
    const int slot = DMA_dest - 1;
    const bool fromVram = bus_of(from) == 2;
    const bool fromWram = from >= 0xC000 && (from < 0xE000 || !hw_CGB);
    if (hw_CGB && address >= 0xC000 && !fromWram)
      return WRAM[(from & 0x1000) ? WRAM_BANK : 0][address & 0x0FFF];
    if (slot >= 0 && slot < 0xA0) {
      const uint8_t value = OAM[slot];
      if (hw_CGB && fromVram)
        OAM[slot] = 0;
      drive_data_bus(address, value);
      return value;
    }
  }
  const uint8_t value = load(address);
  drive_data_bus(address, value);
  return value;
}

uint8_t MemoryBus::load(uint16_t address){
  if(address < 0x8000) return ROM_read(address);
  switch(address >> 12){
  case 0x8: case 0x9: return gb.ppu.VRAM_accessible() ? VRAM[VRAM_BANK][address & 0x1FFF] : 0xFF;
  case 0xA: case 0xB: return cart? cart->read_ram(address) : 0xFF;
  case 0xC: return WRAM[0][address & 0x0FFF];
  case 0xD: return WRAM[WRAM_BANK][address & 0x0FFF];
  case 0xE: return WRAM[0][address & 0x0FFF];
  }
  if(address < 0xFE00) return WRAM[WRAM_BANK][address & 0x0FFF];
  if(address < 0xFF00) return (gb.ppu.OAM_accessible() && !DMA_blocks_OAM()) ? read_oam((uint8_t)address) : 0xFF;
  if(address < 0xFF80) return IO_read(address);
  if(address < 0xFFFF) return HRAM[address - 0xFF80];
  return IE_REGISTER;
}

const uint8_t* MemoryBus::vram(int bank){ return VRAM[bank & 1]; }
const uint8_t * MemoryBus::oam() { return OAM; }
void MemoryBus::oam_bug(uint8_t kind){gb.ppu.OAM_bug(kind, OAM);};
const uint8_t* MemoryBus::bg_palette(){ return BG_pallete; }
const uint8_t* MemoryBus::obj_palette(){ return OBJECT_pallete; }
const std::string& MemoryBus::serial_text(){ return serial_log; }

void MemoryBus::write(uint16_t addr, uint8_t val){
  drive_data_bus(addr, val);
  if (DMA_owns(addr)) {
    const uint16_t from = (uint16_t)(DMA_src - 1);
    const int slot = DMA_dest - 1;
    const bool fromVram = bus_of(from) == 2;
    const bool fromWram = from >= 0xC000 && (from < 0xE000 || !hw_CGB);
    if (slot >= 0 && slot < 0xA0) {
      if (hw_CGB && addr >= 0xC000) {
        if (!fromWram)
          WRAM[(from & 0x1000) ? WRAM_BANK : 0][addr & 0x0FFF] = val;
        return;
      }
      if (!hw_CGB && fromVram) {
        OAM[slot] = val;
        store(from, val);
        return;
      }
      if (fromVram)
        OAM[slot] = 0;
      else if (!hw_CGB && fromWram)
        OAM[slot] &= val;
      else
        OAM[slot] = val;
      if (gb.model().id != HwModel::CGBE || addr >= 0xA000)
        return;
      addr = from;
    }
  }
  store(addr, val);
}

void MemoryBus::store(uint16_t addr, uint8_t val){
  if(addr < 0x8000){
    if(cart) cart->write(addr, val);
    return;
  }
  switch(addr >> 12){
  case 0x8: case 0x9: if(gb.ppu.VRAM_writable())VRAM[VRAM_BANK][addr & 0x1FFF] = val; return;
  case 0xA: case 0xB: if(cart) cart->write_ram(addr, val); return;
  case 0xC: WRAM[0][addr & 0x0FFF] = val; return;
  case 0xD: WRAM[WRAM_BANK][addr & 0x0FFF] = val; return;
  case 0xE: WRAM[0][addr & 0x0FFF] = val; return;
  }
  if(addr < 0xFE00){
    WRAM[WRAM_BANK][addr & 0x0FFF] = val;
    return;
  }
  if(addr < 0xFF00){
    if(gb.ppu.OAM_writable() && !dma_active()) write_oam((uint8_t)addr, val);
    return;
  }
  if(addr < 0xFF80){
    IO_write(addr, val);
    return;
  }
  if(addr < 0xFFFF){
    HRAM[addr - 0xFF80] = val;
    return;
  }
  IE_REGISTER = val;
}

void MemoryBus::set_cheats(const CheatManager *cheats) { cheatList = cheats; }

void MemoryBus::apply_ram_cheats() {
  if (!cheatList)
    return;
  for (const CheatCode &c : cheatList->ram_writes()) {
    if (c.add < 0xC000) { 
      if (cart) cart->cheat_ram((uint32_t)c.bank, c.add, c.val);
    } else if (c.add < 0xD000) {
      WRAM[0][c.add & 0x0FFF] = c.val;
    } else { 
      int bank = (CGB_mode && c.bank >= 0) ? c.bank : WRAM_BANK; 
      if (bank == 0) bank = 1; 
      WRAM[bank & 7][c.add & 0x0FFF] = c.val; 
    } 
  }
}

bool MemoryBus::double_speed() { return CGB_mode && (IO[0x4D] & 0x80) != 0; }

bool MemoryBus::speed_switch() {
  if (!CGB_mode || !(IO[0x4D] & 0x01))
    return false;
  IO[0x4D] &= 0x80;
  return true;
}

void MemoryBus::toggle_speed() { IO[0x4D] ^= 0x80; }

void MemoryBus::state(StateStream &s) {
  s.io(VRAM);
  s.io(WRAM);
  s.io(OAM);
  s.io(IO);
  s.io(HRAM);
  s.io(IE_REGISTER);
  s.io(BG_pallete);
  s.io(OBJECT_pallete);
  s.io(VRAM_BANK, 0, 1);
  s.io(WRAM_BANK, 1, 7);
  s.io(DMA_dest, 0, 0xFF);
  s.io(DMA_src);
  s.io(DMA_clk_acc, 0, 3);
  s.io(DMA_restarting);
  s.io(serial_active);
  s.io(serial_clock);
  s.io(serial_bits, 0, 8);
  s.io(SerialSent);
  s.io(hdma_source);
  s.io(hdma_destination);
  s.io(hdma_remains);
  s.io(hdma_IsActive);
  s.io(hdma_copying);
  s.io(hdma_allowOnWake);
  s.io(data_bus);
  s.io(data_bus_hold, 0, 12);
  s.io(dma_vram_addr);
  s.io(dma_vram_conflict);
  s.io(EXTRA_OAM);
}
