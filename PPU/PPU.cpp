#include "PPU.h"
#include "../Memory/MemoryBus.h"
#include <algorithm> 
#include <cstdint>
#include <cstring>
static const int kLcdOnStartDots = 4;
static const int kOamBugRowBias = 1;
static const int kDmgMode3Start = 84;
static const int kDmgMode3End = 256;

using namespace ppu;

static const uint32_t kDMGShades[4] = {
    0xFFFFFFFF, // white
    0xFFAAAAAA, // light grey
    0xFF555555, // Dark grey
    0xFF000000, // Black
};//highly depends on the pixels 2-bit color index


void PPU::update_LYC() { lycFlag_ = (ly_ == regs_.lyc); }

uint8_t PPU::statMode() const {
  if (!LCD_ON())
    return 0;
  if (!CGB_ && mode_ == PPUMode::OAMSearch && (lcdFirstLine_ || dots_ < 4))
    return 0;
  if (!CGB_ && ly_ == kHEIGHT && dots_ < 4)
    return 0;
  return (uint8_t)mode_;
}

void PPU::update_stat_line() { // handles LCD stat interrupts
  const uint8_t s = regs_.stat;
  const uint8_t m = statMode();
  bool line = LCD_ON() && ((lycFlag_ && (s & 0x40)) || ((CGB_ ? m == 0 : hBlankIrq_) && (s & 0x08)) || (m == 1 && (s & 0x10)) || (!CGB_ && ly_ == 0 && !lcdFirstLine_ && mode_ == PPUMode::OAMSearch && dots_ < 4 && (s & 0x10)) || (m == 2 && (s & 0x20)) || (!CGB_ && mode_ == PPUMode::OAMSearch && !lcdFirstLine_ && ly_ >= 1 && ly_ < kHEIGHT && (s & 0x20))) ;
  if (line && !statLine)
    MemoryBusRequestInterrupt(1);
  statLine = line;
}

//============COLOR_HELPERS============
 
//DMG is digital monochrome hardware it is what gives the greyscale
uint32_t PPU::DMG_color(uint8_t palette, int color) {//converts a DMG palette entry into a greyscale
  return kDMGShades[(palette >> (color * 2)) & 3];
}

uint32_t PPU::CGB_color(const uint8_t *palette, int pal, int color) {//converts a CGB pallete to color
  int i = (pal * 4 + color) * 2;
  uint32_t c = (uint32_t)(palette[i] | (palette[i + 1] << 8));
  uint32_t r = c & 31;
  uint32_t g = (c >> 5) & 31;
  uint32_t b = (c >> 10) & 31;
  r = (r << 3) | (r >> 2);
  g = (g << 3) | (g >> 2);
  b = (b << 3) | (b >> 2);
  return 0xFF000000u | (r << 16) | (g << 8) | b;
}

// initializing PPU
void PPU::init(bool CGB) {
  CGB_ = CGB;
  regs_ = LCDRegisters{};
  dots_ = 0;
  ly_ = 0;
  mode_ = PPUMode::OAMSearch;
  windowLine_ = 0;
  FrameReady_ = false;
  statLine = false;
  update_LYC();
  frame_.fill(0xFFFFFFFF);
}

// timing / state
int PPU::PhaseBound() const {
  if (ly_ >= kHEIGHT)
    return (!CGB_ && dots_ < 4) ? 4 : kDotsPerLine;
  switch (mode_) {
  case PPUMode::OAMSearch:
    if (CGB_)
      return kOAMSearchDots;
    return (!lcdFirstLine_ && dots_ < 4) ? 4 : kDmgMode3Start;
  case PPUMode::Drawing:
    if (!CGB_ && !hBlankIrq_ && hBlankIrqDot_ < mode3End_)
      return hBlankIrqDot_;
    return mode3End_;
  default:
    if (!CGB_ && mode_ == PPUMode::HBlank && !hBlankIrq_ &&
        hBlankIrqDot_ > dots_)
      return hBlankIrqDot_;
    return kDotsPerLine;
  }
}

void PPU::EOL() {
  dots_ = 0;
  lcdFirstLine_ = false;
  hBlankIrq_ = false;
  ly_++;
  if (ly_ == kTotalLines) {
    ly_ = 0;
    windowLine_ = 0;
  }
  if (CGB_)
    update_LYC();
  else
    lycFlag_ = false;
  if (ly_ < kHEIGHT) {
    mode_ = PPUMode::OAMSearch;//visible display
  } else {
    mode_ = PPUMode::VBlank;
    if (ly_ == kHEIGHT && CGB_) {
      MemoryBusRequestInterrupt(0);
      FrameReady_ = true;//tells the display frame is ready
    }
  }
  update_stat_line();
}

void PPU::advancePhase() {//moves PPU from one operating mode to another
  if (ly_ >= kHEIGHT) {//enters into vBlank after all the 144 scanlines are completed
    if (!CGB_ && dots_ == 4) {
      update_LYC();
      update_stat_line();
      if (ly_ == kHEIGHT) {
        MemoryBusRequestInterrupt(0);
        FrameReady_ = true;
        if (!statLine && (regs_.stat & 0x20))
          MemoryBusRequestInterrupt(1);
      }
    } else {
      EOL();
    }
  } else if (mode_ == PPUMode::OAMSearch) {
    if (!CGB_ && !lcdFirstLine_ && dots_ == 4) {
      update_LYC();
      update_stat_line();
      return;
    }
    mode_ = PPUMode::Drawing;
    mode3End_ =
        CGB_ ? kDrawingEndDot
             : (uint16_t)(kDmgMode3End - 3 + (regs_.scx & 7) + spritePenalty());
    hBlankIrqDot_ = (uint16_t)(((mode3End_ + 6) & ~3) - 4);
    update_stat_line();
  } else if (mode_ == PPUMode::Drawing) {
    if (!CGB_ && !hBlankIrq_ && dots_ < mode3End_) {
      hBlankIrq_ = true;
      update_stat_line();
      return;
    }
    renderScanLine();
    mode_ = PPUMode::HBlank;
    if (!CGB_ && !hBlankIrq_ && hBlankIrqDot_ <= dots_)
      hBlankIrq_ = true;
    update_stat_line();
    if(CGB_)MemoryBus_hdma_hblank();
  } else {
    if (!CGB_ && !hBlankIrq_ && dots_ == hBlankIrqDot_ &&
        dots_ < kDotsPerLine) {
      hBlankIrq_ = true;
      update_stat_line();
      return;
    }
    EOL();
  }
}

void PPU::tick(uint32_t dots) {
  if (!LCD_ON())
    return;
  while (dots > 0) {
    const uint32_t bound = (uint32_t)PhaseBound();
    uint32_t step = std::min<uint32_t>(bound - dots_, dots);
    dots_ = (uint16_t)(dots_ + step);
    dots -= step;
    if(dots_ == bound)advancePhase();
  }
}

void PPU::LCDturn_OFF() {
  ly_ = 0;
  dots_ = 0;
  hBlankIrq_ = false;
  lcdFirstLine_ = false;
  mode_ = PPUMode::HBlank;
  windowLine_ = 0;
  statLine = lycFlag_ && (regs_.stat & 0x40);
  frame_.fill(0xFFFFFFFF);  
}

void PPU::LCDturn_ON() {
  hBlankIrq_ = false;
  ly_ = 0;
  dots_ = kLcdOnStartDots;
  lcdFirstLine_ = true;
  mode_ = PPUMode::OAMSearch;
  windowLine_ = 0;
  update_LYC(); 
  update_stat_line();
}

int PPU::spritePenalty() const {
  if (!(regs_.lcdc & 0x02))
    return 0;
  const uint8_t *oam = MemoryBus_OAM();
  const int height = (regs_.lcdc & 0x04) ? 16 : 8;
  int xs[10];
  int n = 0;
  for (int i = 0; i < 40 && n < 10; i++) {
    const int top = (int)oam[i * 4] - 16;
    if ((int)ly_ >= top && (int)ly_ < top + height)
      xs[n++] = oam[i * 4 + 1];
  }
  for (int a = 1; a < n; a++)
    for (int b = a; b > 0 && xs[b - 1] > xs[b]; b--)
      std::swap(xs[b], xs[b - 1]);
  int penalty = 0;
  int lastTile = -1;
  for (int i = 0; i < n; i++) {
    if (xs[i] >= 168)
      continue;
    const int pos = xs[i] + regs_.scx;
    if ((pos >> 3) != lastTile) {
      penalty += std::max(0, 5 - (pos & 7));
      lastTile = pos >> 3;
    }
    penalty += 6;
  }
  return penalty;
}

bool PPU::consumeFrameReady() {
  bool ready = FrameReady_;
  FrameReady_ = false;
  return ready;
}

void PPU::OAM_bug(int kind, uint8_t *oam) {
  if (CGB_ || !LCD_ON() || mode_ != PPUMode::OAMSearch || ly_ >= ppu::kHEIGHT ||
      lcdFirstLine_)
    return;
  const int row = (int)(dots_ >> 2) + kOamBugRowBias;
  if (row < 1 || row > 19)
    return;
  auto word = [&](int r, int w) -> uint16_t {
    return (uint16_t)(oam[r * 8 + w * 2] | (oam[r * 8 + w * 2 + 1] << 8));
  };
  auto set_word0 = [&](int r, uint16_t v) {
    oam[r * 8] = (uint8_t)(v & 0xFF);
    oam[r * 8 + 1] = (uint8_t)(v >> 8);
  };
  auto copy_row = [&](int dst, int src) {
    memcpy(oam + dst * 8, oam + src * 8, 8);
  };
  if (kind == 2 && row >= 4 && row <= 18) {//read during inc/dec
    const uint16_t a = word(row - 2, 0), b = word(row - 1, 0), c = word(row, 0),
                   d = word(row - 1, 2);
    set_word0(row - 1, (uint16_t)((b & (a | c | d)) | (a & c & d)));
    copy_row(row, row - 1);//copies to row
    copy_row(row - 2, row - 1);//and onto the row two b4
  }
   const uint16_t a = word(row, 0), b = word(row - 1, 0), c = word(row - 1, 2);
  if (kind == 0)
    set_word0(row, (uint16_t)(((a ^ c) & (b ^ c)) ^ c));//write corruption
  else
    set_word0(row, (uint16_t)(b | (a & c)));//read corruption (also the second half of "read during inc/dec")
  memcpy(oam + row * 8 + 2, oam + (row - 1) * 8 + 2, 6);
}

//========Rendering========
//Pre-converts every palette entry to ARGB once per scanline, so the pixel

void PPU::buildPaletteLUTs() {
  if (CGB_) {
    const uint8_t *bgPal = MemoryBus_BG_pallete();
    const uint8_t *objPal = MemoryBus_OBJECT_pallete();
    for (int p = 0; p < 8; p++) {
      for (int c = 0; c < 4; c++) {
        bgLUT_[p][c] = CGB_color(bgPal, p, c);
	objLUT_[p][c] = CGB_color(objPal, p, c);
      }
    }
  } else {
    for (int c = 0; c < 4; c++) {
      bgLUT_[0][c] = DMG_color(regs_.bgp,  c);
      objLUT_[0][c] = DMG_color(regs_.obp0, c);
      objLUT_[1][c] = DMG_color(regs_.obp1, c);
    }
  }
}

// for the background and window rendering and the object/sprite rendering

void PPU::renderScanLine() {
  VRAM_[0] = MemoryBus_VRAM(0);
  VRAM_[1] = MemoryBus_VRAM(1);
  OAM_ = MemoryBus_OAM();
  buildPaletteLUTs();
  render_BG_And_Window();
  if (regs_.lcdc & 0x02)
    renderSprites();
}

void PPU::render_BG_And_Window() {
  uint32_t *line = &frame_[ly_ * kWIDTH];
  const bool bgDrawn = CGB_ || (regs_.lcdc & 0x01);
  if (!bgDrawn) {
    std::fill(line, line + kWIDTH, kDMGShades[0]);
    bg_idx_.fill(0);
    bg_pri_.fill(false);
    return;
  }
  const bool win_en = (regs_.lcdc & 0x20) && ly_ >= regs_.wy && regs_.wx <= 166;
  const int winStrt = win_en ? std::max(0, (int)regs_.wx - 7) : kWIDTH;
  const uint16_t bgMap = (regs_.lcdc & 0x08) ? 0x1C00 : 0x1800;
  const uint16_t winMap = (regs_.lcdc & 0x40) ? 0x1C00 : 0x1800;

  if (winStrt > 0)
    TileSpan(0, winStrt, regs_.scx, (ly_ + regs_.scy) & 0xFF, bgMap);
  if (win_en) {
    TileSpan(winStrt, kWIDTH, winStrt + 7 - regs_.wx, windowLine_, winMap);
    windowLine_++;
  }
}


/*

  Draws screen pixels [xStart, xEnd) of the current line from a tile map.
  The tile entry + tile row bytes are fetched ONCE per 8-pixel tile instead
  of once per pixel.
  mapX0   - map X coordinate of the pixel at xStart
  mapY    - map Y coordinate of this scanline
  mapBase - 0x1800 or 0x1C00 (offset inside VRAM)

*/

void PPU::TileSpan(int xStrt, int xEnd, int mapX0, int mapY, uint16_t mapBase) {
  uint32_t *line = &frame_[ly_ * kWIDTH];
  const int tileRowOffset = (mapY >> 3) * 32;
  const int fineY = mapY & 7;
  const bool uTiles = (regs_.lcdc & 0x10) != 0;
  int x = xStrt;
  int mapX = mapX0 & 0xFF;
  while (x < xEnd) {
    // find the tile map entry, retrieve number + attr
    const uint16_t mapAddr = (uint16_t)(mapBase + tileRowOffset + (mapX >> 3));
    const uint8_t tile = VRAM_[0][mapAddr];
    const uint8_t attr = CGB_ ? VRAM_[1][mapAddr] : 0;
    // tile flipping
    const int r = (attr & 0x40) ? 7 - fineY : fineY;
    const bool flipX = (attr & 0x20) != 0;

    // tile data address
    const int tileAddr = uTiles ? tile * 16 : 0x1000 + (int8_t)tile * 16;
    const uint8_t *data = VRAM_[(attr >> 3) & 1] + tileAddr + r * 2;
    const uint8_t lo = data[0];
    const uint8_t hi = data[1];
    const uint32_t *lut = bgLUT_[attr & 7];
    const bool pri = CGB_ && (attr & 0x80);

    const int strtCol = mapX & 7;
    const int n = std::min(8 - strtCol, xEnd - x);
    for (int i = 0; i < n; i++) {
      const int c = strtCol + i;
      const int bit = flipX ? c : 7 - c;
      const int color = (((hi >> bit) & 1) << 1) | ((lo >> bit) & 1);
      bg_idx_[x + i] = (uint8_t)color;
      bg_pri_[x + i] = pri;
      line[x + i] = lut[color];
    }
    x += n;
    mapX = (mapX + n) & 0xFF;
  }
}

namespace {
struct LineSprite {
  int x;
  int OAM_idx;
};
} // namespace

void PPU::renderSprites() {
  const int height = (regs_.lcdc & 0x04) ? 16 : 8;
  LineSprite list[kMaxSpritesPerLine];
  int c = 0;
  for (int i = 0; i < 40 && c < kMaxSpritesPerLine; i++) {
    const int y = OAM_[i * 4] - 16;
    if (ly_ >= y && ly_ < y + height)
      list[c++] = {OAM_[i * 4 + 1] - 8, i};
  }
  if (c == 0)
    return;
  const bool xPri = !CGB_ || (MemoryBus_read(0xFF6C) & 0x01);
  if (xPri) {
    std::stable_sort(
		     list, list+c, [](const LineSprite &a, const LineSprite &b){
		       return a.x < b.x;
		     });
  }
  uint32_t *line = &frame_[ly_ * kWIDTH];
  bool claim[kWIDTH];
  std::memset(claim, 0, sizeof(claim));

  for (int k = 0; k < c; k++) {
    const int s = list[k].OAM_idx;
    const int sx = list[k].x;
    const int y = OAM_[s * 4] - 16;
    uint8_t tile = OAM_[s * 4 + 2];
    const uint8_t attr = OAM_[s * 4 + 3];
    int r = ly_ - y;
    if (attr & 0x40)
      r = height - 1 - r;
    if (height == 16)
      tile = (uint8_t)((tile & 0xFE) | (r >> 3));
    r &= 7;
    const uint8_t *data =
        VRAM_[CGB_ ? ((attr >> 3) & 1) : 0] + tile * 16 + r * 2;
    const uint8_t lo = data[0];
    const uint8_t hi = data[1];
    const bool flipX = (attr & 0x20) != 0;
    const uint32_t *lut = objLUT_[CGB_ ? (attr & 7) : ((attr >> 4) & 1)];

    const int pxStrt = std::max(0, -sx);
    const int pxEnd = std::min(8, kWIDTH - sx);
    for (int px = pxStrt; px < pxEnd; px++) {
      const int x = sx + px;
      if (claim[x])
        continue;
      const int bit = flipX ? px : 7 - px;
      const int color = (((hi >> bit) & 1) << 1) | ((lo >> bit) & 1);
      if (color == 0)
        continue;
      claim[x] = true;
      bool bgWins;
      if (CGB_) {
	bgWins = (regs_.lcdc & 0x01) && bg_idx_[x] != 0 &&
                 (bg_pri_[x] || (attr & 0x80));
      } else {
	bgWins = (attr & 0x80)&& bg_idx_[x] != 0;
      }
      if(!bgWins)line[x] = lut[color];
    }
  }
}

uint8_t PPU::read(uint16_t addr) const {//control and read
  switch (addr) {
  case 0xFF40: return regs_.lcdc;
  case 0xFF41:
    return (uint8_t)(0x80 | (regs_.stat & 0x78) |
                     (LCD_ON() ? ((lycFlag_ ? 0x04 : 0) | statMode()) : (lycFlag_ ? 0x04 : 0)));
  case 0xFF42: return regs_.scy;
  case 0xFF43: return regs_.scx;
  case 0xFF44: return LCD_ON() ? ly_ : 0;
  case 0xFF45: return regs_.lyc;
  case 0xFF47: return regs_.bgp;
  case 0xFF48: return regs_.obp0;
  case 0xFF49: return regs_.obp1;
  case 0xFF4A: return regs_.wy;
  case 0xFF4B: return regs_.wx;
  default:
    return 0xFF;
  }
}

void PPU::write(uint16_t addr, uint8_t val) {//controls and writes 
  switch (addr) {
  case 0xFF40: {
    const bool wasON = LCD_ON();
    regs_.lcdc = val;
    if (wasON && !LCD_ON())
      LCDturn_OFF();
    else if (!wasON && LCD_ON())
      LCDturn_ON();
    break;
  }
  case 0xFF41:
    regs_.stat = val & 0x78;
    update_stat_line();
    break;
  case 0xFF42: regs_.scy = val; break;
  case 0xFF43:
    regs_.scx = val;
    break;
  case 0xFF45:
    regs_.lyc = val;
    if (LCD_ON()) {
      update_LYC();
      update_stat_line();
    }
    break;
  case 0xFF47: regs_.bgp = val; break;
  case 0xFF48: regs_.obp0 = val; break;
  case 0xFF49: regs_.obp1 = val; break;
  case 0xFF4A: regs_.wy = val; break;
  case 0xFF4B: regs_.wx = val; break;
  default: break;
  }
}

// free function wrappers
//provides global interface functions for accessing the PPU instances.
static PPU g_ppu;

void PPU_init(bool CGB) { g_ppu.init(CGB); }
void PPU_tick(uint32_t dots) { g_ppu.tick(dots); }
uint8_t PPU_read(uint16_t addr) { return g_ppu.read(addr); }
void PPU_write(uint16_t addr, uint8_t val) { g_ppu.write(addr, val); }
bool PPU_frame_ready() { return g_ppu.consumeFrameReady(); }
const uint32_t *PPU_FrameBuffer() { return g_ppu.FrameBuffer(); }
bool PPU_LCD_ON() { return g_ppu.LCD_ON(); }
bool PPU_VRAM_accessible() { return g_ppu.VRAM_accessible(); }
bool PPU_OAM_accessible() { return g_ppu.OAM_accessible(); }
bool PPU_VRAM_writable() { return g_ppu.VRAM_writable(); }
bool PPU_OAM_writable() { return g_ppu.OAM_writable(); }
void PPU_OAM_bug(int kind, uint8_t* oam){ g_ppu.OAM_bug(kind, oam); };
