#include "../Cartridge/Cartridge.h"
#include "../Log/logger.h"
#include "../JOYPAD/JOYPAD.h"
#include "../PPU/PPU.h"
#include "../APU/APU.h"
#include "../TIMER/timer.h"
#include "../MODEL/Model.h"
#include "../STATE/StateStream.h"
#include "../CheatEngine/CheatManager.h"
#include "MemoryBus.h"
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

static Cartridge *cart = nullptr;
static const CheatManager* cheatList = nullptr;
static bool CGB_mode = false;
static bool hw_CGB = false;

static uint8_t VRAM [2][0x2000]; //8000 - 9FFF
static uint8_t EXTERNAL_RAM[0x2000]; //A000 - BFFF
static uint8_t WRAM[8][0x2000]; //C000 - DFFF
/*
  Game Boy Color has 2 VRAM and 8 working RAMs primarly to overcome the 8-bit CPU's 16-bit addressing limiter
*/
static uint8_t OAM[0xA0]; //FE00-FE9F
static uint8_t IO[0x80]; //FF00-FF7F
static uint8_t HRAM[0x7F]; //FF80 - FFFE
static uint8_t IE_REGISTER = 0; //FFFF
/*
  Game Boy Color has two major visuals
  1.Backgrounds and window tiles
  2.sprites(characters, objects etc etc)
*/
static uint8_t BG_pallete[64];//for background and window tiles
/*
  GBC supports
  ->8 bg palletes
  ->4 color panels
  ->2 bytes per color
  hence, 8*4*2 = 64 elements
*/
static uint8_t OBJECT_pallete[64];//for sprites and objects

static int VRAM_BANK = 0;//stores which bank is currently selected
static int WRAM_BANK = 1;//stores which bank is currently selected

static const int kDmaStartDelay = 2;
static bool DMA_running = false;
static int DMA_pos = 0;
static uint16_t DMA_src = 0;
static int DMA_startup = 0;
static uint8_t DMA_pending = 0;
static int DMA_clk_acc = 0;
static bool serial_active = false;
static int serial_bits = 0;

//h-blank direct memory access
static uint16_t hdma_source = 0;//stores where the data should be copied FROM
static uint16_t hdma_destination = 0;//stores where the data should be copied TO
static uint8_t hdma_remains = 0;//tracks how many blocks are left to transfer
static bool hdma_IsActive = false;//checks if transfer is active or not

//helps communicate serial output from the emulator
//basically used for the Blargg test
static std::string serial_log;
static std::string serial_line;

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

void MemoryBus_init(Cartridge* c, bool CGB){
  cart = c;
  CGB_mode = CGB;
  hw_CGB = ModelGet().CGB_Hardware;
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
  DMA_running = false;
  DMA_pos = 0;
  DMA_startup = 0;
  DMA_clk_acc = 0;
  serial_active = false;
  serial_bits = 0;
  serial_log.clear();
  serial_line.clear();
  //initializer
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
      memcpy(BG_pallete, kCompatPalette, 8); 
      memcpy(OBJECT_pallete, kCompatPalette, 8); 
      memcpy(OBJECT_pallete + 8, kCompatPalette, 8);
      IO[0x6C] = 0x01;
    }
  }
}

bool MemoryBusCGB_Mode(){ return CGB_mode; }

void MemoryBusRequestInterrupt(uint8_t bit){
  IO[0x0f] |= (uint8_t)(1u << (bit & 0x07));
}

void MemoryBus_set_ly(uint8_t ly) { IO[0x44] = ly; }

static bool IO_unused(uint16_t a) {
  if (a == 0xFF03 || (a >= 0xFF08 && a <= 0xFF0E) || a == 0xFF4E)
    return true;
  if (!CGB_mode)
    return a >= 0xFF4C && a != 0xFF50 && !(hw_CGB && (a == 0xFF4F || (a >= 0xFF68 && a <= 0xFF6C) || (a >= 0xFF72 && a <= 0xFF73) || (a >= 0xFF75 && a <= 0xFF77)));
  return (a >= 0xFF57 && a <= 0xFF67) || (a >= 0xFF6D && a <= 0xFF6F) || a == 0xFF71 || (a >= 0xFF78 && a <= 0xFF7F);
}

static uint8_t IO_read(uint16_t addr) {
  if (IO_unused(addr))
    return 0xFF;
  if ((addr >= 0xFF10 && addr <= 0xFF3F) ||
      (hw_CGB && (addr == 0xFF76 || addr == 0xFF77)))
    return APU_read(addr); // reads and manages the audio
  if(addr >= 0xFF40 && addr <= 0xFF4B && addr != 0xFF46)return PPU_read(addr);
  switch(addr){
  case 0xFF00: return Joypad_read();
  case 0xFF02:
    return (uint8_t)(IO[0x02] | (CGB_mode ? 0x7C : 0x7E));
  case 0xFF04: case 0xFF05: case 0xFF06: case 0xFF07: return Timer_read(addr);//TIMA/TMA/DIV/TAC live in timer
  case 0xFF0F:
    return (uint8_t)(0xE0 | IO[0x0F]);
  case 0xFF50:return 0xFF;
  case 0xFF41: return (uint8_t)(0x80 | IO[0x41]);
  }
  if (hw_CGB) {
    switch(addr){ 
    case 0xFF4F: return (uint8_t)(0xFE | VRAM_BANK); 
    case 0xFF68: return (uint8_t)(0x40 | IO[0x68]); 
    case 0xFF69: return CGB_mode ? BG_pallete[IO[0x68] & 0x3F] : 0xFF; 
    case 0xFF6A: return (uint8_t)(0x40 | IO[0x6A]); 
    case 0xFF6B: return CGB_mode ? OBJECT_pallete[IO[0x6A] & 0x3F] : 0xFF; 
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
  case 0xFF55: return hdma_IsActive ? (uint8_t)((hdma_remains - 1) & 0x7F) : 0xFF;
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
static void OAM_dma(uint8_t high){//DMA::Direct memory access....this stores sprite information
  DMA_pending = high;
  DMA_startup = kDmaStartDelay;
}

static uint8_t ROM_read(uint16_t a) {
  if (!cart)
    return 0xFF;
  const uint8_t v = cart->read(a);
  return cheatList ? cheatList->patchRom(a, v) : v;
}

static uint8_t DMA_read(uint16_t a) {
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

void MemoryBus_DMA_tick(uint8_t clock) {
  DMA_clk_acc += clock;
  while (DMA_clk_acc >= 4) {
    DMA_clk_acc -= 4;
    if (DMA_running && DMA_pos >= 0xA0)
      DMA_running = false;
    if (DMA_startup > 0 && --DMA_startup == 0){
      uint8_t page = DMA_pending;
      if (page >= 0xE0)
        page = (uint8_t)(page - 0x20);
      DMA_src = (uint16_t)(page << 8);
      DMA_pos = 0;
      DMA_running = true;
    }
    if (DMA_running) {
      OAM[DMA_pos] = DMA_read((uint16_t)(DMA_src + DMA_pos));
      DMA_pos++;
    }
  }
}

//another DMA mechanism
static void hdma_CopyBlock(){//copies data into VRAM in 16_byte blocks
  for(int i=0; i< 16; i++){
    VRAM[VRAM_BANK][(hdma_destination + i) & 0x1FFF] = MemoryBus_read((uint16_t)(hdma_source + i));
  }
  hdma_source = (uint16_t)(hdma_source + 16);
  hdma_destination = (uint16_t)((hdma_destination + 16) & 0x1FF0);
}

/*
  HDMA :: H-Blank Direct Memory Access
  The game boy color LCD draws the screen one horizontal scanline @ a time
  after drawing a scanline, the PPU enters a short period called H-Blank(Horizontal Blank)
*/

void MemoryBus_hdma_hblank(){//transfers data into VRAM
  if(!hdma_IsActive)return;
  hdma_CopyBlock();
  hdma_remains--;
  if(hdma_remains == 0) hdma_IsActive = false;
}

static uint8_t SerialSent = 0;

uint16_t MemoryBus_SerialClockBit() {
  if (!serial_active)
    return 0;
  return (CGB_mode && (IO[0x02] & 0x02)) ? 0x0008 : 0x0100;
}

static void serial_finish() {
  char c = (char)SerialSent;
  serial_log += c;
  if (c == '\n') {
    Log_INFO("serial: " + serial_line);
    serial_line.clear();
  } else {
    serial_line += c;
  }
  IO[0x01] = 0xFF;
  IO[0x02] = (uint8_t)(IO[0x02] & ~0x80);
  serial_active = false;
  MemoryBusRequestInterrupt(3);
}

void MemoryBus_SerialEdge() {
  if (!serial_active)
    return;
  IO[0x01] = (uint8_t)((IO[0x01] << 1) | 1);
  if(++serial_bits >= 8)serial_finish();
}

static void serial_strt() {
  serial_active = true;
  serial_bits = 0;
  SerialSent = IO[0x01];
}

static void IO_write(uint16_t addr, uint8_t val) {
  if (addr >= 0xFF10 && addr <= 0xFF3F) {
    APU_write(addr, val);
    return;
  }
  if (addr >= 0xFF40 && addr <= 0xFF4B && addr != 0xFF46) {
    PPU_write(addr, val);
    return;
  }
  switch(addr){
    //FF00 is the joypad register
  case 0xFF00://special DMG registers
    Joypad_write(val);
    return;
  case 0xFF02://serial control register
    IO[0x02] = val;
    if((val & 0x81) == 0x81) serial_strt();
    return;
  case 0xFF04:case 0xFF05:case 0xFF06: case 0xFF07://divider register
    Timer_write(addr, val);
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
    return;
  case 0xFF50:
    IO[0x50] = val;
    return;
  }
  if (hw_CGB) {
    switch(addr){
    case 0xFF4F: VRAM_BANK = val & 0x01; return;
    case 0xFF68: IO[0x68] = (uint8_t)(val & 0xBF); return; 
    case 0xFF69: { if(!CGB_mode) return; uint8_t i = IO[0x68] & 0x3F; BG_pallete[i] = val; if(IO[0x68] & 0x80) IO[0x68] = (uint8_t)(0x80 | ((i + 1) & 0x3F)); return; }
    case 0xFF6A: IO[0x6A] = (uint8_t)(val & 0xBF); return; 
    case 0xFF6B: { if(!CGB_mode) return; uint8_t i = IO[0x6A] & 0x3F; OBJECT_pallete[i] = val; if(IO[0x6A] & 0x80) IO[0x6A] = (uint8_t)(0x80 | ((i + 1) & 0x3F)); return; } 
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
    hdma_source = (uint16_t)((hdma_source & 0x00FF) | (val << 8));
    return;
  case 0xFF52:
    hdma_source = (uint16_t)((hdma_source & 0xFF00) | (val & 0xF0));
    return;
  case 0xFF53:
    hdma_destination = (uint16_t)((hdma_destination & 0x00FF) | ((val & 0x1F) << 8));
    return;
  case 0xFF54:
    hdma_destination = (uint16_t)((hdma_destination & 0xFF00) | (val & 0xF0));
    return;
  case 0xFF55:
    if(hdma_IsActive && !(val & 0x80)){
      hdma_IsActive = false;
      return;
    }
    hdma_remains = (uint8_t)((val & 0x7F) + 1);
    if(val & 0x80){
      hdma_IsActive = true;
    }
    else{
      while(hdma_remains > 0){
	hdma_CopyBlock();
	hdma_remains--;
      }
    }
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

uint8_t MemoryBus_read(uint16_t address){
  if(address < 0x8000) return ROM_read(address);
  switch(address >> 12){
  case 0x8: case 0x9: return PPU_VRAM_accessible() ? VRAM[VRAM_BANK][address & 0x1FFF] : 0xFF;
  case 0xA: case 0xB: return cart? cart->read_ram(address) : 0xFF;
  case 0xC: return WRAM[0][address & 0x0FFF];
  case 0xD: return WRAM[WRAM_BANK][address & 0x0FFF];
  case 0xE: return WRAM[0][address & 0x0FFF];
  }
  if(address < 0xFE00) return WRAM[WRAM_BANK][address & 0x0FFF];
  if(address < 0xFEA0) return (PPU_OAM_accessible() && !DMA_running) ? OAM[address - 0xFE00] : 0xFF;
  if(address < 0xFF00) return 0xFF;
  if(address < 0xFF80) return IO_read(address);
  if(address < 0xFFFF) return HRAM[address - 0xFF80];
  return IE_REGISTER;
}

const uint8_t* MemoryBus_VRAM(int bank){ return VRAM[bank & 1]; }
const uint8_t *MemoryBus_OAM() { return OAM; }
void MemoryBusOAM_bug(uint8_t kind){PPU_OAM_bug(kind, OAM);};
const uint8_t* MemoryBus_BG_pallete(){ return BG_pallete; }
const uint8_t* MemoryBus_OBJECT_pallete(){ return OBJECT_pallete; }
const std::string& MemoryBus_SerialLog(){ return serial_log; }

void MemoryBus_write(uint16_t addr, uint8_t val){
  if(addr < 0x8000){
    if(cart) cart->write(addr, val);
    return;
  }
  switch(addr >> 12){
  case 0x8: case 0x9: if(PPU_VRAM_writable())VRAM[VRAM_BANK][addr & 0x1FFF] = val; return;
  case 0xA: case 0xB: if(cart) cart->write_ram(addr, val); return;
  case 0xC: WRAM[0][addr & 0x0FFF] = val; return;
  case 0xD: WRAM[WRAM_BANK][addr & 0x0FFF] = val; return;
  case 0xE: WRAM[0][addr & 0x0FFF] = val; return;
  }
  if(addr < 0xFE00){
    WRAM[WRAM_BANK][addr & 0x0FFF] = val;
    return;
  }
  if(addr < 0xFEA0){
    if(PPU_OAM_writable() && !DMA_running)OAM[addr - 0xFE00] = val;
    return;
  }
  if(addr < 0xFF00) return;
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

void MemoryBus_set_cheats(const CheatManager *cheats) { cheatList = cheats; }

void MemoryBus_apply_ram_cheats() {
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

bool MemoryBus_DoubleSpeed() { return CGB_mode && (IO[0x4D] & 0x80) != 0; }

bool MemoryBus_SpeedSwitch() {
  if (!CGB_mode || !(IO[0x4D] & 0x01))
    return false;
  IO[0x4D] = (uint8_t)((IO[0x4D] ^ 0x80) & 0x80);
  return true;
}

void MemoryBus_state(StateStream &s) {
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
  s.io(DMA_running);
  s.io(DMA_pos, 0, 0xA0);
  s.io(DMA_src);
  s.io(DMA_startup, 0, kDmaStartDelay);
  s.io(DMA_pending);
  s.io(DMA_clk_acc, 0, 3);
  s.io(serial_active);
  s.io(serial_bits, 0, 8);
  s.io(SerialSent);
  s.io(hdma_source);
  s.io(hdma_destination);
  s.io(hdma_remains);
  s.io(hdma_IsActive);
}
