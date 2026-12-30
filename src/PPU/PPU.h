#pragma once
#include <cstdint>
#include <array>
class StateStream;
struct GameBoyColor;

// const
namespace ppu {
  constexpr int kWIDTH = 160;//screen width
  constexpr int kHEIGHT = 144; // screen height
  constexpr int kTotalLines = 154;
  constexpr int kDotsPerLine = 456;//normal GB scanline lasts 456 dots
  constexpr int kOAMSearchDots = 80;//mode 2
  constexpr int kMaxSpritesPerLine = 10;
  } // namespace ppu

  struct LCDRegisters {
     uint8_t lcdc = 0x91;//controls the lcd configuration
 uint8_t stat = 0;//only the writable interrupt-select bits (0x78) are stored
 uint8_t scy = 0;        // scroll y for verticle bg_scrolling
 uint8_t scx = 0;        // scroll x for horizontal bg_scrolling
 uint8_t ly = 0;
 uint8_t lyc = 0;//stores the current scanline value against which ly is compared to
 uint8_t bgp = 0xFC;//background pallete
 uint8_t obp0 = 0xFF;//object pallete
 uint8_t obp1 = 0xFF; // object pallete 1
 uint8_t wy = 0;//window postioning y-axis
 uint8_t wx = 0; // window positioning x-axis
  };

  /* The PPU drawing engine and the CPU write timing follow
     SameBoy by Lior Halphon, https://github.com/LIJI32/SameBoy
     Expat License, Copyright (c) 2015-2025 Lior Halphon. Permission is hereby
     granted, free of charge, to any person obtaining a copy of this software and
     associated documentation files (the "Software"), to deal in the Software
     without restriction, including without limitation the rights to use, copy,
     modify, merge, publish, distribute, sublicense, and/or sell copies of the
     Software, and to permit persons to whom the Software is furnished to do so,
     subject to the following conditions: the above copyright notice and this
     permission notice shall be included in all copies or substantial portions of
     the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND.
  */
  // PPU
  class PPU {
  public:
    explicit PPU(GameBoyColor &gb) : gb_(&gb) {}
    void boot(bool CGB, bool CGB_HW);
    void init(bool CGB, bool CGB_HW);
    void tick(uint32_t halfDots);
    uint8_t read(uint16_t addr) const;
    void write(uint16_t addr, uint8_t val);
    bool consumeFrameReady(); // returns true once per finished frame
    const uint32_t *FrameBuffer() const { return frame_.data(); }
    bool LCD_ON() const { return (regs_.lcdc & 0x80) != 0; }
    bool VRAM_accessible() const { return !vramReadBlocked_; }
    bool OAM_accessible() const { return !oamReadBlocked_; }
    bool VRAM_writable() const { return !vramWriteBlocked_; }
    bool OAM_writable() const { return !oamWriteBlocked_; }
    bool palettes_blocked() const { return palBlocked_; }
    uint8_t statMode() const { return (uint8_t)(statBits_ & 3); }
    void state(StateStream &s);
    void OAM_bug(int kind, uint8_t *oam);
    void dmaChanged(bool finished);

    void setTileSelGlitch(bool on) { tileSelGlitch_ = on; }
    void setWxJustChanged(bool on) { wxJustChanged_ = on; }
    void disableWindowGlitch() { disableWinGlitch_ = true; }
    bool fetchingObject() const { return duringObjFetch_; }
    bool fetchingWindow() const { return windowBeingFetched_; }
    bool atFirstColumn() const { return posInLine_ == 0; }
    bool atLineStartEdge() const { return state_ == 7; }

  private:
    PPU() = default;
    GameBoyColor *gb_ = nullptr;

    struct Pixel {
      uint8_t color = 0;
      uint8_t palette = 0;
      uint8_t bgPri = 0;
      uint8_t prio = 0;
    };

    void run(int halfDots);
    void statUpdate();
    void wyCheck();
    void LCDturn_OFF();
    void LCDturn_ON();

    void addObject(int index);
    bool lateRevision() const;
    void fetcherStep();
    void updateWxGlitch();
    void renderPixel();
    void pushBgRow();
    void overlayObject(uint8_t palette, uint8_t bgPri, uint8_t prio, bool flipX);
    uint8_t objectMatchX() const;
    uint16_t objectLineAddress(uint8_t y, uint8_t tile, uint8_t flags) const;
    uint8_t vramRead(uint16_t addr) const;
    void syncDma();
    uint8_t oamRead(uint8_t addr) const;
    uint8_t tileSelData(bool &use, bool &revD);

    // color helpers
    static uint32_t DMG_color(uint8_t palette, int color);
    static uint32_t CGB_color(const uint8_t *palette, int pal, int color);

    // state
    bool CGB_ = false;
    bool hwCGB_ = false;
    LCDRegisters regs_;
    bool FrameReady_ = false; // a compelete frame is ready for presentation

    int state_ = 0;
    int wait_ = 0;
    int budget_ = 0;
    int fed_ = 0;
    uint8_t fetcherY_ = 0;
    bool blankFrame_ = false;
    bool spriteBlocked_ = false;
    int cyclesForLine_ = 0;
    uint8_t currentLine_ = 0;
    uint8_t statBits_ = 0;
    int modeForIrq_ = -1;
    int lyForCompare_ = 0;
    bool lycLine_ = false;
    bool statLine_ = false;
    bool oamReadBlocked_ = false, oamWriteBlocked_ = false;
    bool vramReadBlocked_ = false, vramWriteBlocked_ = false;
    bool palBlocked_ = false;
    int accessedOamRow_ = -1;
    int oamIndex_ = 0;

    bool wyTriggered_ = false, wxTriggered_ = false, windowBeingFetched_ = false;
    bool wyCheckScheduled_ = false, wyJustChecked_ = false;
    bool disableWinGlitch_ = false, wxJustChanged_ = false;
    bool insertBgPixel_ = false, wx166Glitch_ = false, cgbWxGlitch_ = false;
    bool activateWindow_ = false;
    uint8_t windowY_ = 0, windowTileX_ = 0;
    uint32_t wyCheckModulo_ = 0;

    uint8_t fetchState_ = 0;
    uint8_t currentTile_ = 0, currentAttr_ = 0;
    uint8_t fetchData_[2] = {0, 0};
    uint8_t dataForSelGlitch_ = 0;
    uint16_t tileIndexAddr_ = 0, tileDataAddr_ = 0;
    bool lastTileset_ = false, tileSelGlitch_ = false;
    uint8_t posInLine_ = 0, lcdX_ = 0;
    bool fracScroll_ = false;

    uint8_t nVisible_ = 0, origVisible_ = 0;
    uint8_t visible_[ppu::kMaxSpritesPerLine] = {};
    uint8_t objX_[ppu::kMaxSpritesPerLine] = {};
    uint8_t objY_[ppu::kMaxSpritesPerLine] = {};
    uint8_t busY_ = 0, busX_ = 0, objFlags_ = 0;
    uint8_t objData_[2] = {0, 0};
    uint16_t objAddr_ = 0;
    bool duringObjFetch_ = false, objAbort_ = false;

    Pixel bgFifo_[8];
    Pixel objFifo_[8];
    uint8_t bgHead_ = 0, bgCount_ = 0, objHead_ = 0, objCount_ = 0;

    std::array<uint32_t, ppu::kWIDTH * ppu::kHEIGHT> frame_{};
  };
