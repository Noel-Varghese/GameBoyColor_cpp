#include "APU.h"
#include "../Log/logger.h"
#include <SDL3/SDL.h>
#include <cmath>
#include <cstring>

static const uint32_t kCPUClock = 4194304;//the master clock;everything derives the timing from this
static const uint32_t kSampleRate = 48000;//output buffer rate
static const int kMaxQueuedBytes = (int)(kSampleRate * 2 * sizeof(float)/5);//caps the audio at 76,800 bytes

static const uint8_t kDuty[4][8] = {//square wave duty look up
  {0, 0, 0, 0, 0, 0, 0, 1},
  {1, 0, 0, 0, 0, 0, 0, 1},
  {1, 0, 0, 0, 0, 1, 1, 1},
  {0, 1, 1, 1, 1, 1, 1, 0},
};

static const uint8_t kWaveShift[4] = {//Maps channel 3 volume setting
  4, 0, 1, 2//4->mute, 0 -> full, 1->half, 2->quarter
};

static const uint8_t kReadMask[0x16] = {//defines which bits are readable when the CPU reads back from each APU register
  0x80, 0x3F, 0x00, 0xFF, 0xBF,
  0xFF, 0x3F, 0x00, 0xFF, 0xBF,
  0x7F, 0xFF, 0x9F, 0xFF, 0xBF,
  0xFF, 0xFF, 0x00, 0x00, 0xBF,
  0x00, 0x00,
};

static const uint8_t kPowerUpRegs[0x16] = {//APU register states at power-on
  0x80, 0xBF, 0xF3, 0xFF, 0xBF,
  0x00, 0x3F, 0x00, 0xFF, 0xBF,
  0x7F, 0xFF, 0x9F, 0xFF, 0xBF,
  0x00, 0xFF, 0x00, 0x00, 0xBF,
  0x77, 0xF3,
};

struct SqChannel{
  bool enabled;
  bool dac;//to see if channel was triggered and if it is active
  int32_t timer;
  uint8_t duty_pos;
  uint16_t length;
  uint8_t volume;
  uint8_t env_timer;//countdown until next envelope step
};

struct WaveCh{
  bool enabled;
  bool dac;
  int32_t timer;
  uint8_t duty_pos;
  uint16_t length;
  uint8_t volume;
  uint8_t env_timer;//envelope timer
};

struct NoiseCh{
  bool enabled;
  bool dac;
  int32_t timer;
  uint16_t LFSR;//linear feedback shift register
  /*
    he most commonly used linear function of single bits is exclusive-or (XOR).
    Thus, an LFSR is most often a shift register whose input bit is driven by the XOR of some bits of the overall shift register value.
   */
  uint16_t length;
  uint8_t volume;
  uint8_t env_timer;
};

static bool cgb_mode = false;
static bool power = true;
static uint8_t regs[0x17];
static uint8_t wave_RAM[16];
