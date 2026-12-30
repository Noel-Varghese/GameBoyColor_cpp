#include "PPU.h"
#include "../CORE/GameBoyColor.h"
#include "../CPU/CPU.h"
#include "../Memory/MemoryBus.h"
#include "../MODEL/Model.h"
#include "../STATE/StateStream.h"
#include <cstdint>
#include <cstring>

using namespace ppu;

static const uint32_t kDMGShades[4] = {
    0xFFFFFFFF, // white
    0xFFAAAAAA, // light grey
    0xFF555555, // Dark grey
    0xFF000000, // Black
};//highly depends on the pixels 2-bit color index


#define PPU_SLEEP(id, dots)                                                    \
  do {                                                                         \
    state_ = (id);                                                             \
    wait_ = (dots) * 2;                                                        \
    if (budget_ <= wait_) {                                                    \
      wait_ -= budget_;                                                        \
      budget_ = 0;                                                             \
      return;                                                                  \
    }                                                                          \
    budget_ -= wait_;                                                          \
    wait_ = 0;                                                                 \
    [[fallthrough]];                                                           \
  case (id):;                                                                  \
  } while (0)

void PPU::statUpdate() {
  if (!LCD_ON())
    return;
  if (gb_->bus.dma_active() && (statBits_ & 3) == 2)
    statBits_ &= (uint8_t)~3;
  const bool previous = statLine_;
  if (lyForCompare_ != -1 || (!lateRevision() && !gb_->bus.double_speed())) {
    if (lyForCompare_ == (int)regs_.lyc) {
      lycLine_ = true;
      statBits_ |= 4;
    } else {
      if (lyForCompare_ != -1)
        lycLine_ = false;
      statBits_ &= (uint8_t)~4;
    }
  }
  switch (modeForIrq_) {
  case 0: statLine_ = (regs_.stat & 0x08) != 0; break;
  case 1: statLine_ = (regs_.stat & 0x10) != 0; break;
  case 2: statLine_ = (regs_.stat & 0x20) != 0; break;
  default: statLine_ = false; break;
  }
  if ((regs_.stat & 0x40) && lycLine_)
    statLine_ = true;
  if (statLine_ && !previous)
    gb_->bus.request_interrupt(1);
}

bool PPU::lateRevision() const { return gb_->model().id >= HwModel::CGBD; }

void PPU::dmaChanged(bool finished) {
  if (finished && state_ == 8)
    statBits_ |= 2;
  statUpdate();
}

void PPU::wyCheck() {
  if (!LCD_ON())
    return;
  uint8_t line = currentLine_;
  if ((!hwCGB_ || gb_->bus.double_speed()) && lyForCompare_ != -1)
    line = (uint8_t)lyForCompare_;
  if ((regs_.lcdc & 0x20) && regs_.wy == line)
    wyTriggered_ = true;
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
void PPU::init(bool CGB, bool CGB_HW) {
  GameBoyColor *const owner = gb_;
  *this = PPU();
  gb_ = owner;
  CGB_ = CGB;
  hwCGB_ = CGB_HW;
  frame_.fill(0xFFFFFFFF);
}

void PPU::tick(uint32_t halfDots) {
  if (!LCD_ON())
    return;
  int n = (int)halfDots;
  fed_ = 0;
  if (wyTriggered_) {
    wyCheckScheduled_ = false;
  } else if (wyCheckScheduled_) {
    const int skew = gb_->bus.double_speed() ? 6 : (hwCGB_ ? 0 : 2);
    const int check = 8 - (int)((wyCheckModulo_ + skew) & 7);
    if (n >= check) {
      wyCheckScheduled_ = false;
      wyCheckModulo_ += check;
      run(check);
      wyCheck();
      if (state_ == 21 && hwCGB_ && !gb_->bus.double_speed())
        wyJustChecked_ = true;
      n -= check;
    }
  }
  wyCheckModulo_ += n;
  run(n);
}

void PPU::run(int halfDots) {
  budget_ += halfDots;
  fed_ += halfDots;
  if (budget_ <= wait_) {
    wait_ -= budget_;
    budget_ = 0;
    return;
  }
  budget_ -= wait_;
  wait_ = 0;

  switch (state_) {
  case 0:
    if (!hwCGB_)
      PPU_SLEEP(23, 1);
    currentLine_ = 0;
    windowY_ = 0xFF;
    wyTriggered_ = false;
    posInLine_ = (uint8_t)-16;
    fracScroll_ = false;
    lyForCompare_ = 0;
    statBits_ &= (uint8_t)~3;
    modeForIrq_ = -1;
    oamReadBlocked_ = oamWriteBlocked_ = false;
    vramReadBlocked_ = vramWriteBlocked_ = false;
    palBlocked_ = false;
    cyclesForLine_ = kOAMSearchDots - 4;
    statUpdate();
    PPU_SLEEP(2, kOAMSearchDots - 4);
    oamWriteBlocked_ = true;
    cyclesForLine_ += 2;
    statUpdate();
    PPU_SLEEP(34, 2);
    nVisible_ = origVisible_ = 0;
    cyclesForLine_ += 8;
    statBits_ |= 3;
    modeForIrq_ = 3;
    oamWriteBlocked_ = oamReadBlocked_ = true;
    vramReadBlocked_ = vramWriteBlocked_ = !hwCGB_ || gb_->bus.double_speed();
    cyclesForLine_ += 2;
    PPU_SLEEP(37, 2);
    palBlocked_ = true;
    cyclesForLine_ += 3;
    PPU_SLEEP(38, 3);
    vramReadBlocked_ = vramWriteBlocked_ = true;
    wxTriggered_ = false;
    goto mode3Start;

    while (true) {
      for (; currentLine_ < kHEIGHT; currentLine_++) {
        wyCheck();
        oamWriteBlocked_ = hwCGB_ && !gb_->bus.double_speed();
        accessedOamRow_ = 0;
        PPU_SLEEP(35, 2);
        oamWriteBlocked_ = hwCGB_;
        PPU_SLEEP(6, 1);
        regs_.ly = currentLine_;
        oamReadBlocked_ = !gb_->bus.double_speed() || lateRevision();
        lyForCompare_ = currentLine_ ? -1 : 0;
        if (currentLine_ != 0) {
          modeForIrq_ = 2;
          statBits_ &= (uint8_t)~3;
        } else if (!hwCGB_) {
          statBits_ &= (uint8_t)~3;
        }
        statUpdate();
        PPU_SLEEP(7, 1);
        oamReadBlocked_ = oamWriteBlocked_ = true;
        statBits_ = (uint8_t)((statBits_ & ~3) | 2);
        modeForIrq_ = 2;
        lyForCompare_ = currentLine_;
        wyCheck();
        statUpdate();
        modeForIrq_ = -1;
        statUpdate();
        nVisible_ = origVisible_ = 0;

        for (oamIndex_ = 0; oamIndex_ < 40; oamIndex_++) {
          spriteBlocked_ = gb_->dma_blocks_sprites((uint32_t)(fed_ - budget_ + 2));
          if (hwCGB_)
            addObject(oamIndex_);
          PPU_SLEEP(8, 2);
          if (!hwCGB_) {
            addObject(oamIndex_);
            accessedOamRow_ = (oamIndex_ & ~1) * 4 + 8;
          }
          if (oamIndex_ == 37) {
            vramReadBlocked_ = !hwCGB_;
            vramWriteBlocked_ = false;
            palBlocked_ = false;
            oamWriteBlocked_ = hwCGB_;
          }
        }
        cyclesForLine_ = kOAMSearchDots + 4;
        origVisible_ = nVisible_;
        accessedOamRow_ = -1;
        statBits_ |= 3;
        modeForIrq_ = 3;
        vramReadBlocked_ = vramWriteBlocked_ = true;
        palBlocked_ = false;
        oamWriteBlocked_ = oamReadBlocked_ = true;
        statUpdate();
        cyclesForLine_ += 3;
        PPU_SLEEP(10, 3);
        palBlocked_ = true;
        cyclesForLine_ += 2;
        PPU_SLEEP(32, 2);

      mode3Start:
        disableWinGlitch_ = false;
        objHead_ = objCount_ = 0;
        bgHead_ = 0;
        bgCount_ = 8;
        for (Pixel &px : bgFifo_)
          px = Pixel{};
        lcdX_ = 0;
        fetchState_ = 0;
        while (true) {
          wx166Glitch_ = false;
          if (wyJustChecked_) {
            wyJustChecked_ = false;
          } else if (!wxTriggered_ && wyTriggered_ && (regs_.lcdc & 0x20)) {
            activateWindow_ = false;
            if (regs_.wx == 0) {
              activateWindow_ =
                  posInLine_ == (uint8_t)-7 ||
                  (posInLine_ == (uint8_t)-16 && (regs_.scx & 7)) ||
                  (posInLine_ >= (uint8_t)-15 && posInLine_ <= (uint8_t)-8);
            } else if (regs_.wx < 166 + (hwCGB_ ? 1 : 0)) {
              if (regs_.wx == (uint8_t)(posInLine_ + 7)) {
                activateWindow_ = true;
              } else if (!hwCGB_ && regs_.wx == (uint8_t)(posInLine_ + 6) &&
                         !wxJustChanged_) {
                activateWindow_ = true;
                if (!gb_->model().SuperGameBoy && lcdX_ > 0)
                  lcdX_--;
              }
            }
            if (activateWindow_) {
              windowY_++;
              windowTileX_ = 0;
              bgHead_ = bgCount_ = 0;
              if (regs_.wx == 0 && (regs_.scx & 7) && !hwCGB_) {
                cyclesForLine_ += 1;
                PPU_SLEEP(42, 1);
              } else if (regs_.wx == 166) {
                wx166Glitch_ = true;
              }
              wxTriggered_ = true;
              fetchState_ = 0;
              windowBeingFetched_ = true;
            } else if (!hwCGB_ && regs_.wx == 166 &&
                       regs_.wx == (uint8_t)(posInLine_ + 7)) {
              windowY_++;
            }
          }
          if (regs_.wx == (uint8_t)(posInLine_ + 7) && (!hwCGB_ || regs_.wx == 0) &&
              wxTriggered_ && !windowBeingFetched_ && fetchState_ == 0 &&
              bgCount_ == 8)
            insertBgPixel_ = true;

          while (nVisible_ != 0 && objX_[nVisible_ - 1] < objectMatchX())
            nVisible_--;
          duringObjFetch_ = true;
          while (nVisible_ != 0 && ((regs_.lcdc & 0x02) || hwCGB_) &&
                 objX_[nVisible_ - 1] == objectMatchX()) {
            while (fetchState_ < 5 || bgCount_ == 0) {
              fetcherStep();
              cyclesForLine_++;
              PPU_SLEEP(27, 1);
              if (objAbort_)
                goto abortObject;
            }
            fetcherStep();
            cyclesForLine_++;
            PPU_SLEEP(41, 1);
            if (objAbort_)
              goto abortObject;
            fetcherStep();
            syncDma();
            busY_ = oamRead((uint8_t)(visible_[nVisible_ - 1] * 4 + 2));
            objFlags_ = oamRead((uint8_t)(visible_[nVisible_ - 1] * 4 + 3));
            cyclesForLine_ += 2;
            PPU_SLEEP(20, 2);
            if (objAbort_)
              goto abortObject;
            syncDma();
            objAddr_ = objectLineAddress(objY_[nVisible_ - 1], busY_, objFlags_);
            objData_[0] = vramRead(objAddr_);
            cyclesForLine_ += 2;
            PPU_SLEEP(39, 2);
            if (objAbort_)
              goto abortObject;
            duringObjFetch_ = false;
            cyclesForLine_++;
            objAddr_ = objectLineAddress(objY_[nVisible_ - 1], busY_, objFlags_);
            syncDma();
            objData_[1] = vramRead((uint16_t)(objAddr_ + 1));
            PPU_SLEEP(40, 1);
            overlayObject(
                (uint8_t)(CGB_ ? (objFlags_ & 7) : ((objFlags_ >> 4) & 1)),
                (uint8_t)(objFlags_ & 0x80),
                (uint8_t)((CGB_ && !(gb_->bus.read(0xFF6C) & 1))
                              ? visible_[nVisible_ - 1]
                              : 0),
                (objFlags_ & 0x20) != 0);
            dataForSelGlitch_ = vramRead((uint16_t)(objAddr_ + 1));
            nVisible_--;
          }
        abortObject:
          objAbort_ = false;
          duringObjFetch_ = false;

          renderPixel();
          fetcherStep();
          if (posInLine_ == kWIDTH)
            break;
          cyclesForLine_++;
          PPU_SLEEP(21, 1);
          if (wx166Glitch_) {
            modeForIrq_ = 0;
            statUpdate();
          }
        }
        posInLine_ = (uint8_t)-16;
        fracScroll_ = false;
        if (fetchState_ == 4 || fetchState_ == 5)
          fetchData_[1] = fetchData_[0];
        while (lcdX_ < kWIDTH && currentLine_ < kHEIGHT) {
          const int at = currentLine_ * kWIDTH + lcdX_;
          frame_[at] = lcdX_ ? frame_[at - 1] : 0xFFFFFFFF;
          lcdX_++;
        }
        if (currentLine_ == kHEIGHT - 1)
          windowY_ = 0xFF;
        if (!hwCGB_ && wyTriggered_ && (regs_.lcdc & 0x20) && regs_.wx == 166) {
          wxTriggered_ = true;
          windowTileX_ = 1;
          windowY_++;
        } else {
          wxTriggered_ = false;
        }
        if (!gb_->bus.double_speed()) {
          statBits_ &= (uint8_t)~3;
          modeForIrq_ = 0;
          oamReadBlocked_ = lateRevision();
          oamWriteBlocked_ = false;
          vramReadBlocked_ = vramWriteBlocked_ = false;
        }
        cyclesForLine_++;
        PPU_SLEEP(22, 1);

        statBits_ &= (uint8_t)~3;
        modeForIrq_ = 0;
        oamReadBlocked_ = oamWriteBlocked_ = false;
        vramReadBlocked_ = vramWriteBlocked_ = false;
        statUpdate();
        cyclesForLine_ += 2;
        PPU_SLEEP(33, 2);
        palBlocked_ = !gb_->bus.double_speed();
        gb_->bus.hdma_hblank();
        cyclesForLine_ += 2;
        PPU_SLEEP(36, 2);
        palBlocked_ = false;
        if (cyclesForLine_ > kDotsPerLine - 2)
          cyclesForLine_ = kDotsPerLine - 2;
        PPU_SLEEP(11, kDotsPerLine - cyclesForLine_ - 2);
        cyclesForLine_ = 0;
        PPU_SLEEP(31, 2);
        if (currentLine_ != kHEIGHT - 1)
          modeForIrq_ = 2;
      }

      for (; currentLine_ < kTotalLines - 1; currentLine_++) {
        lyForCompare_ = -1;
        statUpdate();
        PPU_SLEEP(26, 2);
        regs_.ly = currentLine_;
        if (currentLine_ == kHEIGHT && !statLine_ && (regs_.stat & 0x20))
          gb_->bus.request_interrupt(1);
        PPU_SLEEP(12, 2);
        lyForCompare_ = currentLine_;
        statUpdate();
        PPU_SLEEP(24, 1);
        if (currentLine_ == kHEIGHT) {
          statBits_ = (uint8_t)((statBits_ & ~3) | 1);
          gb_->bus.request_interrupt(0);
          if (!statLine_ && (regs_.stat & 0x20))
            gb_->bus.request_interrupt(1);
          modeForIrq_ = 1;
          statUpdate();
          if (blankFrame_) {
            frame_.fill(0xFFFFFFFF);
            blankFrame_ = false;
          }
          FrameReady_ = true; //tells the display frame is ready
        }
        PPU_SLEEP(13, kDotsPerLine - 5);
      }

      lyForCompare_ = -1;
      statUpdate();
      PPU_SLEEP(19, 2);
      regs_.ly = 153;
      PPU_SLEEP(14, lateRevision() ? 2 : 4);
      if (!lateRevision() && !gb_->bus.double_speed())
        regs_.ly = 0;
      lyForCompare_ = 153;
      statUpdate();
      PPU_SLEEP(15, lateRevision() ? 4 : 2);
      regs_.ly = 0;
      lyForCompare_ = (lateRevision() || gb_->bus.double_speed()) ? 153 : -1;
      statUpdate();
      PPU_SLEEP(16, 4);
      lyForCompare_ = 0;
      statUpdate();
      PPU_SLEEP(29, 12);
      PPU_SLEEP(17, kDotsPerLine - 24);
      currentLine_ = 0;
      wyTriggered_ = false;
    }
  }
}


void PPU::syncDma() {
  if (gb_->bus.dma_active() && fed_ > budget_)
    gb_->catch_up_dma((uint32_t)(fed_ - budget_));
}

uint8_t PPU::vramRead(uint16_t addr) const {
  return gb_->bus.ppu_vram(addr);
}

uint8_t PPU::oamRead(uint8_t addr) const {
  return gb_->bus.ppu_oam(addr);
}

void PPU::addObject(int index) {
  const bool halted = gb_->cpu.is_halted();
  const bool dma = halted ? gb_->bus.dma_active() : spriteBlocked_;
  if (!dma || halted) {
    busY_ = oamRead((uint8_t)(index * 4));
    busX_ = oamRead((uint8_t)(index * 4 + 1));
  }
  if (nVisible_ == kMaxSpritesPerLine || (dma && halted))
    return;
  const int height = (regs_.lcdc & 0x04) ? 16 : 8;
  const int top = (int)busY_ - 16;
  if (top > currentLine_ || top + height <= currentLine_)
    return;
  int j = 0;
  while (j < nVisible_ && objX_[j] > busX_)
    j++;
  std::memmove(visible_ + j + 1, visible_ + j, nVisible_ - j);
  std::memmove(objX_ + j + 1, objX_ + j, nVisible_ - j);
  std::memmove(objY_ + j + 1, objY_ + j, nVisible_ - j);
  visible_[j] = (uint8_t)index;
  objX_[j] = busX_;
  objY_[j] = busY_;
  nVisible_++;
}


uint8_t PPU::objectMatchX() const {
  const uint8_t x = (uint8_t)(posInLine_ + 8);
  return x > (uint8_t)-16 ? 0 : x;
}


uint16_t PPU::objectLineAddress(uint8_t y, uint8_t tile, uint8_t flags) const {
  const bool tall = (regs_.lcdc & 0x04) != 0;
  int row = (currentLine_ - y) & (tall ? 0x0F : 0x07);
  if (flags & 0x40)
    row ^= tall ? 0x0F : 0x07;
  int addr = (tall ? (tile & 0xFE) : tile) * 16 + row * 2;
  if (CGB_ && (flags & 0x08))
    addr += 0x2000;
  return (uint16_t)addr;
}

void PPU::overlayObject(uint8_t palette, uint8_t bgPri, uint8_t prio, bool flipX) {
  while (objCount_ < 8) {
    objFifo_[(objHead_ + objCount_) & 7] = Pixel{};
    objCount_++;
  }
  for (int i = 0; i < 8; i++) {
    const int bit = flipX ? i : 7 - i;
    const uint8_t color = (uint8_t)(((objData_[0] >> bit) & 1) |
                                    (((objData_[1] >> bit) & 1) << 1));
    Pixel &t = objFifo_[(objHead_ + i) & 7];
    if (color != 0 && (t.color == 0 || t.prio > prio))
      t = Pixel{color, palette, bgPri, prio};
  }
}


void PPU::pushBgRow() {
  bgHead_ = 0;
  bgCount_ = 8;
  const bool flipX = (currentAttr_ & 0x20) != 0;
  for (int i = 0; i < 8; i++) {
    const int bit = flipX ? i : 7 - i;
    bgFifo_[i] = Pixel{(uint8_t)(((fetchData_[0] >> bit) & 1) |
                                 (((fetchData_[1] >> bit) & 1) << 1)),
                       (uint8_t)(currentAttr_ & 7),
                       (uint8_t)(currentAttr_ & 0x80), 0};
  }
}


void PPU::updateWxGlitch() {
  if (!hwCGB_)
    return;
  if (!(regs_.lcdc & 0x20) || !wyTriggered_) {
    cgbWxGlitch_ = false;
    return;
  }
  if (regs_.wx == 0) {
    cgbWxGlitch_ = (uint8_t)(posInLine_ + 16) <= 8 ||
                   (posInLine_ == (uint8_t)-7 && fracScroll_);
    return;
  }
  cgbWxGlitch_ =
      (uint8_t)(posInLine_ + 7 + (windowBeingFetched_ ? 1 : 0)) == regs_.wx;
}

uint8_t PPU::tileSelData(bool &use, bool &revD) {
  revD = false;
  if (lastTileset_) {
    if (gb_->model().id == HwModel::CGBD) {
      revD = true;
      use = false;
      tileDataAddr_ &= (uint16_t)~0x1000;
      return 0;
    }
    use = !(currentTile_ & 0x80);
    return currentTile_;
  }
  use = true;
  return dataForSelGlitch_;
}

void PPU::fetcherStep() {
  const auto row = [this]() {
    return (uint8_t)(wxTriggered_ ? windowY_ : currentLine_ + regs_.scy);
  };
  switch (fetchState_) {
  case 0: {
    updateWxGlitch();
    if (!(regs_.lcdc & 0x20))
      wxTriggered_ = false;
    int map = 0x1800;
    if ((regs_.lcdc & 0x08) && !wxTriggered_)
      map = 0x1C00;
    else if ((regs_.lcdc & 0x40) && wxTriggered_)
      map = 0x1C00;
    int x;
    if (wxTriggered_)
      x = windowTileX_;
    else if ((uint8_t)(posInLine_ + 16) < 8)
      x = regs_.scx >> 3;
    else
      x = ((regs_.scx + posInLine_ + 8 - ((hwCGB_ && !duringObjFetch_) ? 1 : 0)) / 8) & 0x1F;
    if (lateRevision())
      fetcherY_ = row();
    tileIndexAddr_ = (uint16_t)(map + x + row() / 8 * 32);
    fetchState_++;
    break;
  }
  case 1:
    if (!cgbWxGlitch_) {
      syncDma();
      currentTile_ = vramRead(tileIndexAddr_);
      currentAttr_ = CGB_ ? vramRead((uint16_t)(tileIndexAddr_ + 0x2000)) : 0;
    }
    fetchState_++;
    break;
  case 2:
  case 4: {
    updateWxGlitch();
    lastTileset_ = (regs_.lcdc & 0x10) != 0;
    int addr = lastTileset_ ? currentTile_ * 16 : 0x1000 + (int8_t)currentTile_ * 16;
    if (currentAttr_ & 0x08)
      addr += 0x2000;
    const int flip = (currentAttr_ & 0x40) ? 7 : 0;
    const uint8_t y = lateRevision() ? fetcherY_ : row();
    tileDataAddr_ = (uint16_t)(addr + ((y & 7) ^ flip) * 2 + (fetchState_ == 4 ? 1 : 0));
    fetchState_++;
    break;
  }
  case 3: {
    if (cgbWxGlitch_) {
      fetchData_[0] = fetchData_[1];
      fetchState_++;
      break;
    }
    bool glitched = false, revD = false;
    syncDma();
    if (tileSelGlitch_)
      fetchData_[0] = tileSelData(glitched, revD);
    if (!glitched)
      fetchData_[0] = vramRead(tileDataAddr_);
    if (lastTileset_ && tileSelGlitch_)
      dataForSelGlitch_ = vramRead(tileDataAddr_);
    else if (revD)
      dataForSelGlitch_ = vramRead((uint16_t)(tileDataAddr_ & ~0x1000));
    fetchState_++;
    break;
  }
  case 5: {
    if (cgbWxGlitch_) {
      fetchData_[1] = fetchData_[0];
      fetchState_++;
      if (wxTriggered_)
        windowTileX_ = (uint8_t)((windowTileX_ + 1) & 0x1F);
      break;
    }
    bool glitched = false, revD = false;
    syncDma();
    if (tileSelGlitch_) {
      fetchData_[1] = tileSelData(glitched, revD);
      if (revD)
        tileDataAddr_--;
    }
    if (!glitched)
      dataForSelGlitch_ = fetchData_[1] = vramRead(tileDataAddr_);
    if (lastTileset_ && tileSelGlitch_)
      dataForSelGlitch_ = vramRead(tileDataAddr_);
    else if (revD)
      dataForSelGlitch_ = vramRead(1);
    if (wxTriggered_)
      windowTileX_ = (uint8_t)((windowTileX_ + 1) & 0x1F);
    [[fallthrough]];
  }
  default:
    fetchState_ = 6;
    if (bgCount_ > 0)
      break;
    if (wyTriggered_ && !(regs_.lcdc & 0x20) && !hwCGB_ && !disableWinGlitch_) {
      uint8_t column = (uint8_t)(posInLine_ + 7);
      if (column > 167)
        column = 0;
      if (regs_.wx == column) {
        bgHead_ = (uint8_t)((bgHead_ - 1) & 7);
        bgFifo_[bgHead_] = Pixel{};
        bgCount_ = 1;
        break;
      }
    }
    pushBgRow();
    fetchState_ = 0;
    break;
  }
}

void PPU::renderPixel() {
  if (nVisible_ != 0 && ((regs_.lcdc & 0x02) || hwCGB_) && objX_[nVisible_ - 1] == 0)
    return;
  if (bgCount_ == 0)
    return;

  Pixel bg;
  if (insertBgPixel_) {
    insertBgPixel_ = false;
  } else {
    bg = bgFifo_[bgHead_];
    bgHead_ = (uint8_t)((bgHead_ + 1) & 7);
    bgCount_--;
  }
  bool bgPriority = bg.bgPri != 0;
  Pixel obj;
  bool drawObj = false;
  if (objCount_) {
    obj = objFifo_[objHead_];
    objHead_ = (uint8_t)((objHead_ + 1) & 7);
    objCount_--;
    if (obj.color && (regs_.lcdc & 0x02)) {
      drawObj = true;
      bgPriority |= obj.bgPri != 0;
    }
  }

  if ((uint8_t)(posInLine_ + 16) < 8) {
    if (posInLine_ == (uint8_t)-17) {
      posInLine_ = (uint8_t)-16;
    } else if ((posInLine_ & 7) == (regs_.scx & 7)) {
      posInLine_ = (uint8_t)-8;
    } else if (windowBeingFetched_ && (posInLine_ & 7) == 6 && (regs_.scx & 7) == 7) {
      posInLine_ = (uint8_t)-8;
    } else if (posInLine_ == (uint8_t)-9) {
      posInLine_ = (uint8_t)-16;
      return;
    } else {
      fracScroll_ = true;
    }
  }
  windowBeingFetched_ = false;
  if (posInLine_ >= kWIDTH) {
    posInLine_++;
    return;
  }

  bool bgEnabled = true;
  if (!(regs_.lcdc & 0x01)) {
    if (CGB_)
      bgPriority = false;
    else
      bgEnabled = false;
  }
  const int color = bgEnabled ? bg.color : 0;
  if (color && bgPriority)
    drawObj = false;

  uint32_t out;
  if (drawObj) {
    if (CGB_) {
      out = CGB_color(gb_->bus.obj_palette(), obj.palette, obj.color);
    } else {
      const uint8_t pal = obj.palette ? regs_.obp1 : regs_.obp0;
      out = hwCGB_ ? CGB_color(gb_->bus.obj_palette(), obj.palette, (pal >> (obj.color * 2)) & 3)
                   : DMG_color(pal, obj.color);
    }
  } else if (CGB_) {
    out = CGB_color(gb_->bus.bg_palette(), bg.palette, color);
  } else {
    out = hwCGB_ ? CGB_color(gb_->bus.bg_palette(), 0, (regs_.bgp >> (color * 2)) & 3)
                 : DMG_color(regs_.bgp, color);
  }
  if (lcdX_ < kWIDTH && currentLine_ < kHEIGHT)
    frame_[currentLine_ * kWIDTH + lcdX_] = out;
  posInLine_++;
  lcdX_++;
}

void PPU::LCDturn_OFF() {
  if (statBits_ & 3)
    gb_->bus.hdma_hblank();
  state_ = wait_ = budget_ = cyclesForLine_ = 0;
  regs_.ly = 0;
  currentLine_ = 0;
  statBits_ &= (uint8_t)~3;
  lyForCompare_ = 0;
  accessedOamRow_ = -1;
  wyTriggered_ = false;
  oamReadBlocked_ = oamWriteBlocked_ = false;
  vramReadBlocked_ = vramWriteBlocked_ = false;
  palBlocked_ = false;
  duringObjFetch_ = windowBeingFetched_ = false;
  frame_.fill(0xFFFFFFFF);
}

void PPU::LCDturn_ON() {
  state_ = wait_ = budget_ = cyclesForLine_ = 0;
  wyCheckModulo_ = 0;
  wxTriggered_ = false;
  wyTriggered_ = false;
  objAbort_ = false;
  blankFrame_ = true;
}

bool PPU::consumeFrameReady() {
  bool ready = FrameReady_;
  FrameReady_ = false;
  return ready;
}

void PPU::OAM_bug(int kind, uint8_t *oam) {
  if (hwCGB_ || !LCD_ON() || accessedOamRow_ < 8)
    return;
  const int row = accessedOamRow_ >> 3;
  if (row > 19)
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

uint8_t PPU::read(uint16_t addr) const {//control and read
  switch (addr) {
  case 0xFF40: return regs_.lcdc;
  case 0xFF41: return (uint8_t)(0x80 | (regs_.stat & 0x78) | statBits_);
  case 0xFF42: return regs_.scy;
  case 0xFF43: return regs_.scx;
  case 0xFF44: return regs_.ly;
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
    const uint8_t old = regs_.lcdc;
    if (!(old & 0x80) && (val & 0x80)) {
      LCDturn_ON();
    } else if ((old & 0x80) && !(val & 0x80)) {
      LCDturn_OFF();
    } else if (!hwCGB_ && (old & 0x02) && !(val & 0x02) && duringObjFetch_) {
      objAbort_ = true;
      cyclesForLine_ -= wait_ / 2;
      wait_ = 0;
    }
    regs_.lcdc = val;
    wyCheckScheduled_ = true;
    break;
  }
  case 0xFF41:
    regs_.stat = val & 0x78;
    if (gb_->bus.double_speed() && state_ == 8 && oamIndex_ == 0 &&
        wait_ == 0 && (val & 0x20)) {
      modeForIrq_ = 2;
      statUpdate();
      modeForIrq_ = -1;
    } else {
      statUpdate();
    }
    break;
  case 0xFF42: regs_.scy = val; break;
  case 0xFF43:
    regs_.scx = val;
    break;
  case 0xFF45:
    if (state_ == 29 && hwCGB_) {
      lyForCompare_ = 153;
      statUpdate();
      lyForCompare_ = 0;
    }
    regs_.lyc = val;
    if (!hwCGB_ || (state_ != 35 && state_ != 26 && state_ != 15 && state_ != 16)) {
      if (state_ == 14 && hwCGB_) {
        lyForCompare_ = 153;
        statUpdate();
        lyForCompare_ = -1;
      } else {
        statUpdate();
      }
    }
    break;
  case 0xFF47: regs_.bgp = val; break;
  case 0xFF48: regs_.obp0 = val; break;
  case 0xFF49: regs_.obp1 = val; break;
  case 0xFF4A:
    regs_.wy = val;
    wyCheckScheduled_ = true;
    break;
  case 0xFF4B: regs_.wx = val; break;
  default: break;
  }
}

void PPU::state(StateStream &s) {
  s.io(spriteBlocked_);
  s.io(fetcherY_);
  s.io(blankFrame_);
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
  s.io(FrameReady_);
  s.io(frame_);
  s.io(state_, 0, 63);
  s.io(wait_, -1, 4 * kDotsPerLine);
  s.io(cyclesForLine_, -kDotsPerLine, 2 * kDotsPerLine);
  s.io(currentLine_, 0, kTotalLines - 1);
  s.io(statBits_, 0, 7);
  s.io(modeForIrq_, -1, 3);
  s.io(lyForCompare_, -1, 255);
  s.io(lycLine_);
  s.io(statLine_);
  s.io(oamReadBlocked_);
  s.io(oamWriteBlocked_);
  s.io(vramReadBlocked_);
  s.io(vramWriteBlocked_);
  s.io(palBlocked_);
  s.io(accessedOamRow_, -1, 0xA0);
  s.io(oamIndex_, 0, 40);
  s.io(wyTriggered_);
  s.io(wxTriggered_);
  s.io(windowBeingFetched_);
  s.io(wyCheckScheduled_);
  s.io(wyJustChecked_);
  s.io(disableWinGlitch_);
  s.io(wxJustChanged_);
  s.io(insertBgPixel_);
  s.io(wx166Glitch_);
  s.io(cgbWxGlitch_);
  s.io(activateWindow_);
  s.io(windowY_);
  s.io(windowTileX_, 0, 31);
  s.io(wyCheckModulo_);
  s.io(fetchState_, 0, 6);
  s.io(currentTile_);
  s.io(currentAttr_);
  s.io(fetchData_);
  s.io(dataForSelGlitch_);
  s.io(tileIndexAddr_, 0, 0x3FFF);
  s.io(tileDataAddr_, 0, 0x3FFF);
  s.io(lastTileset_);
  s.io(tileSelGlitch_);
  s.io(posInLine_);
  s.io(lcdX_);
  s.io(fracScroll_);
  s.io(nVisible_, 0, kMaxSpritesPerLine);
  s.io(origVisible_, 0, kMaxSpritesPerLine);
  for (uint8_t &i : visible_)
    s.io(i, 0, 39);
  s.io(objX_);
  s.io(objY_);
  s.io(busY_);
  s.io(busX_);
  s.io(objFlags_);
  s.io(objData_);
  s.io(objAddr_, 0, 0x3FFF);
  s.io(duringObjFetch_);
  s.io(objAbort_);
  for (Pixel *queue : {bgFifo_, objFifo_})
    for (int i = 0; i < 8; i++) {
      s.io(queue[i].color, 0, 3);
      s.io(queue[i].palette, 0, 7);
      s.io(queue[i].bgPri);
      s.io(queue[i].prio, 0, 39);
    }
  s.io(bgHead_, 0, 7);
  s.io(bgCount_, 0, 8);
  s.io(objHead_, 0, 7);
  s.io(objCount_, 0, 8);
}

// free function wrappers
//provides global interface functions for accessing the PPU instances.
void PPU::boot(bool CGB, bool CGB_HW) {
  init(CGB, CGB_HW);
  tick(gb_->model().ppu_Dot * 2);
  consumeFrameReady();
}
