#include "PPU.h"
#include "../Memory/MemoryBus.h"
#include <cstring>

static const int kWIDTH = 160; // default width
static const int kHEIGHT = 144; // default height
static const uint32_t kDMGShades[4] = {
    0xFFFFFFFF, // white
    0xFFAAAAAA, // light grey
    0xFF555555, // Dark grey
    0xFF000000, // Black
};//highly depends on the pixels 2-bit color index

static bool CGB_mode = false;
static uint8_t lcdc = 0x91;//controls the lcd configuration
static uint8_t stat_enable = 0;//LCD status
static uint8_t scy = 0;        // scroll y for verticle bg_scrolling
static uint8_t scx = 0;        // scroll x for horizontal bg_scrolling
static uint8_t ly = 0;
static uint8_t lyc = 0;//stores the current scanline value against which ly is compared to
static uint8_t bgp = 0xFC;//background pallete
static uint8_t obp0 = 0xFF;//object pallete
static uint8_t obp1 = 0xFF; // object pallete 1
static uint8_t wy = 0;//window postioning y-axis
static uint8_t wx = 0; // window positioning x-axis

//PPU timing and state
static uint16_t dot = 0; // one dot represents one dot cycle
/*
  a normal gameboy scanline lasts 456 dots
 */
static uint8_t mode = 0;
/*

  Tracks which of the four PPU operating modes is currently active.
  
Mode	Name	Purpose
0	HBlank	Finishing a scanline
1	VBlank	Waiting between frames
2	OAM Search	Finding visible sprites
3	Drawing	Rendering pixels

*/
static bool lyc_flag = false;//stores which scanline matches the LY compare registers
static bool stat_line = false;//tracks the compined LCD stat interrupt signal
static uint8_t window_line = 0;//tracks how many scanlines have been rendered
static bool FrameReady = false;//indicates if the final frame has been stored
static uint32_t FrameBuffer[kWIDTH * kHEIGHT];//indicates that compelete frame is ready for presentation
static uint8_t bg_idx[kWIDTH];//stores bg_color index
static bool bg_pri[kWIDTH];//Stores the CGB background priority information for each pixel

static inline bool LCD_ON() { return (lcdc & 0x80) != 0; }//checks if LCD is enabled

static void update_LCD() { lyc_flag = (ly == lyc); }

static void update_stat_line() {
  bool line = LCD_ON() && ((lyc_flag && (stat_enable & 0x40)) ||
                           (mode == 0 && (stat_enable & 0x08)) ||
                           (mode == 1 && (stat_enable & 0x10)) ||
                           (mode == 2 && (stat_enable & 0x20)));
  if (line && !stat_line)
    MemoryBusRequestInterrupt(1);
  stat_line = line;
}








