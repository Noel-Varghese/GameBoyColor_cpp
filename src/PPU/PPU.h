#pragma once
#include <cstdint>
#include <array>
class StateStream;

// const
namespace ppu {
  constexpr int kWIDTH = 160;//screen width
  constexpr int kHEIGHT = 144; // screen height
  constexpr int kTotalLines = 154;
  constexpr int kDotsPerLine = 456;//normal GB scanline lasts 456 dots
  constexpr int kOAMSearchDots = 80;//mode 2
  constexpr int kDrawingEndDot = 252;//mode 3
  constexpr int kMaxSpritesPerLine = 10;
  } // namespace ppu

  // PPU operating modes
/*

  Tracks which of the four PPU operating modes is currently active.
  
Mode	Name	Purpose
0	HBlank	Finishing a scanline
1	VBlank	Waiting between frames
2	OAM Search	Finding visible sprites
3	Drawing	Rendering pixels

*/
  enum class PPUMode : uint8_t {
    HBlank = 0,
    VBlank = 1,
    OAMSearch = 2,
    Drawing = 3,
  };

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

  // PPU
  class PPU {
  public:
    explicit PPU(bool CGB = false, bool CGB_HW = false) { init(CGB, CGB_HW); }
    void init(bool CGB, bool CGB_HW);
    void tick(uint32_t dots); // advance ppu by dot cycles
    uint8_t read(uint16_t addr) const;
    void write(uint16_t addr, uint8_t val);
    bool consumeFrameReady(); // returns true once per finished frame
    const uint32_t *FrameBuffer() const { return frame_.data(); }
    bool LCD_ON() const { return (regs_.lcdc & 0x80) != 0; }
    bool VRAM_accessible() const {
      if (!LCD_ON() || mode_ == PPUMode::HBlank || mode_ == PPUMode::VBlank)
        return true;
      if (mode_ == PPUMode::Drawing)
        return false;
      return hwCGB_ || lcdFirstLine_ || dots_ < 80 ;
    }
    bool OAM_accessible() const {
      if (!LCD_ON() || mode_ == PPUMode::HBlank || mode_ == PPUMode::VBlank)
        return true;
      return !hwCGB_ && lcdFirstLine_ && mode_ == PPUMode::OAMSearch;
    }
    bool VRAM_writable() const {
      return !LCD_ON() || mode_ != PPUMode::Drawing;
    }
    bool OAM_writable() const {
      if (!LCD_ON() || mode_ == PPUMode::HBlank || mode_ == PPUMode::VBlank)
        return true;
      if (mode_ == PPUMode::Drawing)
        return false;
      return !hwCGB_ && (lcdFirstLine_ || dots_ < 4 || dots_ >= 80);
    }
    uint8_t statMode() const;
    void state(StateStream &s);
    void OAM_bug(int kind, uint8_t *oam);

  private:
    // timing and stats
    int PhaseBound() const; // dot at which current phase ends
    void advancePhase();
    int spritePenalty() const;
    void EOL();
    void LCDturn_OFF();
    void LCDturn_ON();

    // interrupts
    void update_LYC();
    void update_stat_line();

    // rendering
    void renderScanLine();
    void buildPaletteLUTs(); // inorder to covert palettes b4 hand to ARGB once per scanline
    void render_BG_And_Window();
    void TileSpan(int xStrt, int xEnd, int mapX0, int mapY, uint16_t mapBase);
    void renderSprites();

    struct DmgPipe {
      int x = 0;
      int step = 0;
      int tileCol = 0;
      bool win = false;
      bool winStarted = false;
      bool wyOk = false;
      bool firstFetch = true;
      int discard = 0;
      int stall = 0;
      int popHold = 0;
      int lastTile = -1;
      uint8_t tile = 0, lo = 0, hi = 0;
      uint8_t fifo[16] = {};
      int head = 0, count = 0;
      int nSpr = 0;
      int sprX[10] = {}, sprIdx[10] = {};
      bool sprDone[10] = {};
    };

    DmgPipe pipe_;
    uint8_t palOld_[3] = {0, 0, 0};
    uint8_t lcdcOut_ = 0;
    uint8_t lcdcOutNew_ = 0;
    int lcdcOutDelay_ = 0;
    int palGlitch_[3] = {0, 0, 0};
    uint8_t sprCol_[ppu::kWIDTH] = {};
    uint8_t sprAttr_[ppu::kWIDTH] = {};
    void pipeStrt();
    void pipeRun(int dots);
    void pipeDot();
    void pipeFetcherDot();
    void pipePopDot();
    void pipeFetchSprite(int k);
    void pipeFinish();
    
    // color helpers
    static uint32_t DMG_color(uint8_t palette, int color);
    uint32_t pipeShade(int which, uint8_t reg, int idx);
    static uint32_t CGB_color(const uint8_t *palette, int pal, int color);

    // state
    bool CGB_ = false;
    bool hwCGB_ = false;
    LCDRegisters regs_;
    PPUMode mode_ = PPUMode::OAMSearch;
    uint16_t dots_ = 0;//dot counter inside the current scanline
    uint8_t ly_ = 0;//current scanline
    bool lycFlag_ = false;//comparrison for LY == LYC
    bool statLine = false;//combines stat interrupt line
    uint8_t windowLine_ = 0;//window line counter
    bool FrameReady_ = false; // a compelete frame is ready for presentation
    bool lcdFirstLine_ = false;
    uint16_t hBlankIrqDot_ = 0;
    bool hBlankIrq_ = false;
    uint16_t mode3End_ = 252;

    std::array<uint32_t, ppu::kWIDTH * ppu::kHEIGHT> frame_{};

    // per scanline scratch data
    std::array<uint8_t, ppu::kWIDTH> bg_idx_{};//2-bit background color index
    std::array<bool, ppu::kWIDTH> bg_pri_{};   // CGB background priority

    // per scanline look-up tables
    uint32_t bgLUT_[8][4]{};
    uint32_t objLUT_[8][4]{};

    // per scanline mem pointers(fetched once)
    const uint8_t *VRAM_[2] = {nullptr, nullptr};
    const uint8_t *OAM_ = nullptr;
  };

void PPU_init(bool cgb, bool CGB_HW);
void PPU_tick(uint32_t dots);
uint8_t PPU_read(uint16_t add);
void PPU_write(uint16_t add, uint8_t val);
bool PPU_frame_ready();
const uint32_t *PPU_FrameBuffer();
bool PPU_LCD_ON();
bool PPU_VRAM_accessible();
bool PPU_OAM_accessible(); // dedicated 160 byte memory region
bool PPU_VRAM_writable();
bool PPU_OAM_writable();
void PPU_OAM_bug(int kind, uint8_t* oam);
void PPU_state(StateStream &s);
