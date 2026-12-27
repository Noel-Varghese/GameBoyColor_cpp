#include "PPU.h"
#include "../Memory/MemoryBus.h"
#include "../MODEL/Model.h"
#include "../STATE/StateStream.h"
#include <algorithm> 
#include <cstdint>
#include <cstring>


static const int kLcdOnStartDots = 4;
static const int kOamBugRowBias = 1;
static const int kDmgMode3Start = 84;
static const int kDmgMode3End = 256;
static const int kPipeLead = -2;
static const int kPaletteGlitchDots = 1;
static const int kPipePushWhenLeft = 1;
static const int kPipeFirstPopDelay = 0;
static const int kPipeReadTile = 0;
static const int kPipeReadLo = 2;
static const int kPipeReadHi = 3;
static const int kPipePushAt = (kPipeReadHi + 1 > 6) ? kPipeReadHi + 1 : 6;
static const int kLcdcOutDelay = 2;
static const int kPipeLeadCgb = -1;
static const int kPaletteGlitchDotsCgb = 0;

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
  if (mode_ == PPUMode::OAMSearch && (lcdFirstLine_ || dots_ < 4))
    return 0;
  if (!hwCGB_ && ly_ == kHEIGHT && dots_ < 4)
    return 0;
  return (uint8_t)mode_;
}

void PPU::update_stat_line() { // handles LCD stat interrupts
  const uint8_t s = regs_.stat;
  const uint8_t m = statMode();
  bool line = LCD_ON() && ((lycFlag_ && (s & 0x40)) || (hBlankIrq_ && (s & 0x08)) || (m == 1 && (s & 0x10)) || (!hwCGB_ && ly_ == 0 && !lcdFirstLine_ && mode_ == PPUMode::OAMSearch && dots_ < 4 && (s & 0x10)) || (m == 2 && (s & 0x20)) || (mode_ == PPUMode::OAMSearch && !lcdFirstLine_ && ly_ >= 1 && ly_ < kHEIGHT && (s & 0x20)));
  if (line && !statLine)
    MemoryBusRequestInterrupt(1);
  statLine = line;
}

//============COLOR_HELPERS============
 
//DMG is digital monochrome hardware it is what gives the greyscale
uint32_t PPU::DMG_color(uint8_t palette, int color) {//converts a DMG palette entry into a greyscale
  return kDMGShades[(palette >> (color * 2)) & 3];
}

uint32_t PPU::pipeShade(int which, uint8_t reg, int idx) {
  const int shade = (reg >> (idx * 2)) & 3;
  if (!hwCGB_)
    return kDMGShades[shade];
  return which == 0 ? CGB_color(MemoryBus_BG_pallete(), 0, shade) : CGB_color(MemoryBus_OBJECT_pallete(), which - 1, shade);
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
void PPU::init(bool CGB, bool CGB_HW) {
  CGB_ = CGB;
  hwCGB_ = CGB_HW;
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
    return (dots_ < 4) ? 4 : kDotsPerLine;
  switch (mode_) {
  case PPUMode::OAMSearch:
    if (CGB_)
      return kOAMSearchDots;
    return (!lcdFirstLine_ && dots_ < 4) ? 4 : kDmgMode3Start;
  case PPUMode::Drawing:
    if (!hBlankIrq_ && hBlankIrqDot_ < mode3End_)
      return hBlankIrqDot_;
    return mode3End_;
  default:
    if (mode_ == PPUMode::HBlank && !hBlankIrq_ &&
        hBlankIrqDot_ > dots_)
      return hBlankIrqDot_;
    return kDotsPerLine;
  }
}

void PPU::EOL() {
  dots_ = 0;
  lcdFirstLine_ = false;
  hBlankIrq_ = false;
  if (!CGB_ && ly_ < kHEIGHT && mode_ != PPUMode::OAMSearch)
    pipeFinish();
  ly_++;
  if (ly_ == kTotalLines) {
    ly_ = 0;
    windowLine_ = 0;
  }
  if (hwCGB_)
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
  if (hwCGB_ && ly_ == kHEIGHT && !statLine && (regs_.stat & 0x20))
    MemoryBusRequestInterrupt(1);   
}

void PPU::advancePhase() {//moves PPU from one operating mode to another
  if (ly_ >= kHEIGHT) {//enters into vBlank after all the 144 scanlines are completed
    if (dots_ == 4) {
      update_LYC();
      update_stat_line();
      if (ly_ == kHEIGHT) {
        MemoryBusRequestInterrupt(0);
        FrameReady_ = true;
        if (!hwCGB_ && !statLine && (regs_.stat & 0x20))
          MemoryBusRequestInterrupt(1);
      }
    } else {
      EOL();
    }
  } else if (mode_ == PPUMode::OAMSearch) {
    if (!lcdFirstLine_ && dots_ == 4) {
      update_LYC();
      update_stat_line();
      return;
    }
    mode_ = PPUMode::Drawing;
    if (!CGB_)
      pipeStrt();
    mode3End_ = (uint16_t)(kDmgMode3End - 3 + (regs_.scx & 7) + spritePenalty());
    hBlankIrqDot_ = (uint16_t)(((mode3End_ + 6) & ~3) - 4);
    update_stat_line();
  } else if (mode_ == PPUMode::Drawing) {
    if (!hBlankIrq_ && dots_ < mode3End_) {
      hBlankIrq_ = true;
      update_stat_line();
      return;
    }
    renderScanLine();
    mode_ = PPUMode::HBlank;
    if (!hBlankIrq_ && hBlankIrqDot_ <= dots_)
      hBlankIrq_ = true;
    update_stat_line();
    if(CGB_)MemoryBus_hdma_hblank();
  } else {
    if (!hBlankIrq_ && dots_ == hBlankIrqDot_ &&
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
    if (!CGB_ && (mode_ == PPUMode::Drawing ||
                  (mode_ == PPUMode::HBlank && ly_ < kHEIGHT)))
      pipeRun((int)step);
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

void PPU::pipeStrt() {
  DmgPipe &p = pipe_;
  p = DmgPipe();
  VRAM_[0] = MemoryBus_VRAM(0);
  OAM_ = MemoryBus_OAM();
  std::memset(sprCol_, 0, sizeof(sprCol_));
  lcdcOut_ = lcdcOutNew_ = regs_.lcdc;
  lcdcOutDelay_ = 0;
  p.discard = regs_.scx & 7;
  p.wyOk = ly_ >= regs_.wy;
  const int height = (regs_.lcdc & 0x04) ? 16 : 8;
  for (int i = 0; i < 40 && p.nSpr < 10; i++) {
    const int top = (int)OAM_[i * 4] - 16;
    if ((int)ly_ >= top && (int)ly_ < top + height) {
      p.sprX[p.nSpr] = OAM_[i * 4 + 1];
      p.sprIdx[p.nSpr] = i;
      p.nSpr++;
    }
  }
  for (int a = 1; a < p.nSpr; a++){
    for (int b = a; b > 0 && p.sprX[b - 1] > p.sprX[b]; b--) {
      std::swap(p.sprX[b], p.sprX[b - 1]);
      std::swap(p.sprIdx[b], p.sprIdx[b - 1]);
    }
  }
  const int lead = hwCGB_ ? kPipeLeadCgb : kPipeLead;
  if (lead >= 0)
    pipeRun(lead);
  else
    p.stall = -lead;
}

void PPU::pipeRun(int dots) {
  for (int i = 0; i < dots; i++)
    pipeDot();
}

void PPU::pipeDot() {
  DmgPipe &p = pipe_;
  struct GlitchTick {
    int *g;
    ~GlitchTick() {
      for (int i = 0; i < 3; i++)
        if (g[i] > 0)
          g[i]--;
    }
  } glitchTick{palGlitch_};
  if (lcdcOutDelay_ > 0 && --lcdcOutDelay_ == 0) lcdcOut_ = lcdcOutNew_;
  if (p.x >= kWIDTH) return;
  if (p.stall > 0) {
    p.stall--;
    return;
  }
  pipeFetcherDot();
  pipePopDot();
}

void PPU::pipeFetcherDot() {
  DmgPipe &p = pipe_;
  if (p.step < kPipePushAt) {
    if (p.step == kPipeReadTile) {
      uint16_t base;
      int mapX, mapY;
      if (p.win) {
        base = (regs_.lcdc & 0x40) ? 0x1C00 : 0x1800;
        mapX = p.tileCol;
	mapY = windowLine_;
      } else {
	base = (regs_.lcdc & 0x08) ? 0x1C00 : 0x1800;
        mapX = ((regs_.scx >> 3) + p.tileCol) & 31;
        mapY = (ly_ + regs_.scy) & 255;
      }
      p.tile = VRAM_[0][base + (mapY >> 3) * 32 + (mapX & 31)];
    }
    if (p.step == kPipeReadLo || p.step == kPipeReadHi) {
      const int fineY = p.win ? (windowLine_ & 7) : ((ly_ + regs_.scy) & 7);
      const int addr = ((regs_.lcdc & 0x10) ? p.tile * 16 : 0x1000 + (int8_t)p.tile * 16) + fineY * 2;
      if (p.step == kPipeReadLo)
        p.lo = VRAM_[0][addr];
      if (p.step == kPipeReadHi)
        p.hi = VRAM_[0][addr + 1];
    }
    p.step++;
    return;
  }
  if (p.count > kPipePushWhenLeft) return;
  if (p.firstFetch) {
    p.firstFetch = false;
    p.step = 0;
    return;
  }
  for (int i = 0; i < 8; i++) {
    const int bit = 7 - i;
    p.fifo[(p.head + p.count + i) & 15] = (uint8_t)((((p.hi >> bit) & 1) << 1) | ((p.lo >> bit) & 1));
  }
  if (p.tileCol == 0) p.popHold = kPipeFirstPopDelay;
  p.count += 8;
  p.tileCol++;
  p.step = 0;
}

void PPU::pipeFetchSprite(int k) {
  const int s = pipe_.sprIdx[k];
  const int height = (regs_.lcdc & 0x04) ? 16 : 8;
  const int top = (int)OAM_[s * 4] - 16;
  uint8_t tile = OAM_[s * 4 + 2];
  const uint8_t attr = OAM_[s * 4 + 3];
  int r = (int)ly_ - top;
  if (attr & 0x40)
    r = height - 1 - r;
  if (height == 16)
    tile = (uint8_t)((tile & 0xFE) | (r >> 3));
  r &= 7;
  const uint8_t lo = VRAM_[0][tile * 16 + r * 2];
  const uint8_t hi = VRAM_[0][tile * 16 + r * 2 + 1];
  const int sx = pipe_.sprX[k] - 8;
  for (int px = 0; px < 8; px++) {
    const int x = sx + px;
    if (x < 0 || x >= kWIDTH)
      continue;
    const int bit = (attr & 0x20) ? px : 7 - px;
    const int color = (((hi >> bit) & 1) << 1) | ((lo >> bit) & 1);
    if (color != 0 && sprCol_[x] == 0) {
      sprCol_[x] = (uint8_t)color;
      sprAttr_[x] = attr;
    }
  }
}

void PPU::pipePopDot() {
  DmgPipe &p = pipe_;
  if (p.count == 0)
    return;
  if (p.popHold > 0) {
    p.popHold--;
    return;
  }
  if (!p.win && !p.winStarted && (regs_.lcdc & 0x20) && p.wyOk && regs_.wx <= 166 &&
      ((regs_.wx >= 7 && p.x == regs_.wx - 7) || (regs_.wx < 7 && p.x == 0))) {
    p.win = true;
    p.winStarted = true;
    p.count = 0;
    p.step = 0;
    p.tileCol = 0;
    p.discard = regs_.wx < 7 ? 7 - regs_.wx : 0;
    return;
  }
  if (p.discard > 0) {
    p.head++;
    p.count--;
    p.discard--;
    return;
  }
  if (regs_.lcdc & 0x02) {
    int stall = 0;
    for (int k = 0; k < p.nSpr; k++) {
      if (p.sprDone[k] || p.sprX[k] - 8 > p.x) continue;
      p.sprDone[k] = true;
      if (p.sprX[k] >= 168)
        continue;
      const int pos = p.sprX[k] + regs_.scx;
      if ((pos >> 3) != p.lastTile) {
        stall += std::max(0, 5 - (pos & 7));
        p.lastTile = pos >> 3;
      }
      stall += 6;
      pipeFetchSprite(k);
    }
    if (stall > 0) {
      p.stall = stall - 1;
      return;
    }
  }
  const uint8_t raw = p.fifo[p.head++ & 15];
  p.count--;
  const int bgIdx = (lcdcOut_ & 0x01) ? raw : 0;
  const uint8_t bgpNow =
      palGlitch_[0] ? (uint8_t)(regs_.bgp | palOld_[0]) : regs_.bgp;
  uint32_t shade = pipeShade(0, bgpNow, bgIdx);;
  if ((lcdcOut_ & 0x02) && sprCol_[p.x] != 0) {
    const uint8_t a = sprAttr_[p.x];
    if (!((a & 0x80) && bgIdx != 0)) {
      const int which = (a & 0x10) ? 2 : 1;
      const uint8_t cur = (a & 0x10) ? regs_.obp1 : regs_.obp0;
      const uint8_t pal = palGlitch_[which] ? (uint8_t)(cur | palOld_[which]) : cur;
      shade = pipeShade(which, pal, sprCol_[p.x]);
    }
  }
  frame_[ly_ * kWIDTH + p.x] = shade;
  p.x++;
}

void PPU::pipeFinish() {
  int gaurd = 4000;
  while (pipe_.x < kWIDTH && gaurd-- > 0)
    pipeDot();
  if(pipe_.winStarted)windowLine_++;
}

bool PPU::consumeFrameReady() {
  bool ready = FrameReady_;
  FrameReady_ = false;
  return ready;
}

void PPU::OAM_bug(int kind, uint8_t *oam) {
  if (hwCGB_ || !LCD_ON() || mode_ != PPUMode::OAMSearch || ly_ >= ppu::kHEIGHT ||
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
  if(!CGB_)return;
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
    lcdcOutNew_ = val;
    lcdcOutDelay_ = kLcdcOutDelay;
    if (kLcdcOutDelay == 0) lcdcOut_ = val;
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
  case 0xFF47: palOld_[0] = regs_.bgp; palGlitch_[0] = hwCGB_ ? kPaletteGlitchDotsCgb : kPaletteGlitchDots; 
    regs_.bgp = val; break;
  case 0xFF48: palOld_[1] = regs_.obp0; palGlitch_[1] = hwCGB_ ? kPaletteGlitchDotsCgb : kPaletteGlitchDots; 
    regs_.obp0 = val; break;
  case 0xFF49: palOld_[2] = regs_.obp1; palGlitch_[2] = hwCGB_ ? kPaletteGlitchDotsCgb : kPaletteGlitchDots; 
    regs_.obp1 = val; break;
  case 0xFF4A: regs_.wy = val; break;
  case 0xFF4B: regs_.wx = val; break;
  default: break;
  }
}

void PPU::state(StateStream &s) {
  s.io(regs_.lcdc);
  s.io(regs_.stat);
  s.io(regs_.scy);
  s.io(regs_.scx);
  s.io(regs_.ly);
  s.io(regs_.lyc);
  s.io(regs_.bgp);
  s.io(regs_.obp0);
  s.io(regs_.obp1);
  s.io(regs_.wy);
  s.io(regs_.wx);
  s.ioEnum(mode_, PPUMode::Drawing);
  s.io(dots_, 0, kDotsPerLine - 1);
  s.io(ly_, 0, kTotalLines - 1);
  s.io(lycFlag_);
  s.io(statLine);
  s.io(windowLine_);
  s.io(FrameReady_);
  s.io(lcdFirstLine_);
  s.io(hBlankIrqDot_, 0, kDotsPerLine);
  s.io(hBlankIrq_);
  s.io(mode3End_, 0, kDotsPerLine);
  s.io(frame_);

  
  DmgPipe &p = pipe_;
  s.io(p.x, 0, kWIDTH);
  s.io(p.step, 0, kPipePushAt);
  s.io(p.tileCol, 0, 255);
  s.io(p.win);
  s.io(p.winStarted);
  s.io(p.wyOk);
  s.io(p.firstFetch);
  s.io(p.discard, 0, 255);
  s.io(p.stall, 0, 1023);
  s.io(p.popHold, 0, 255);
  s.io(p.lastTile);
  s.io(p.tile);
  s.io(p.lo);
  s.io(p.hi);
  s.io(p.fifo);
  s.io(p.head, 0, 1 << 20);
  s.io(p.count, 0, 16);
  s.io(p.nSpr, 0, kMaxSpritesPerLine);
  s.io(p.sprX);
  for (int &idx : p.sprIdx)
    s.io(idx, 0, 39);
  s.io(p.sprDone);
  s.io(palOld_);
  s.io(lcdcOut_);
  s.io(lcdcOutNew_);
  s.io(lcdcOutDelay_, 0, kLcdcOutDelay);
  s.io(palGlitch_);
  s.io(sprCol_);
  s.io(sprAttr_);

  if (s.loading()) { 
    VRAM_[0] = MemoryBus_VRAM(0);
    VRAM_[1] = MemoryBus_VRAM(1);
    OAM_ = MemoryBus_OAM();
  }
}

// free function wrappers
//provides global interface functions for accessing the PPU instances.
static PPU g_ppu;

void PPU_init(bool CGB, bool CGB_HW) {
  g_ppu.init(CGB, CGB_HW);
  g_ppu.tick(ModelGet().ppu_Dot);
  g_ppu.consumeFrameReady();
}
void PPU_tick(uint32_t dots) { g_ppu.tick(dots); }
void PPU_state(StateStream &s) { g_ppu.state(s); }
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
