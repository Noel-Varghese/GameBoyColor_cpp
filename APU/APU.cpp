#include "APU.h"
#include "../Log/logger.h"
#include <SDL3/SDL.h>
#include <cmath>
#include <cstring>

static const uint32_t kCPUClock = 4194304;//the master clock;everything derives the timing from this
static const uint32_t kSampleRate = 48000;//output buffer rate
static const int kChunkFrames = 512;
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
  uint8_t pos;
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
static uint8_t FrameStep = 0;

static SqChannel sq1, sq2;
static WaveCh wav;
static NoiseCh noise;

//all the sweeps: CH1's pitch-bend mechanism
//channel 1 freq variables
static bool sweepEnabled = false;//bit 7 of 0xFF10
static uint8_t sweepTimer = 0;
static uint16_t sweep_shadow = 0;//helps calculate next freq without modifying the current one
static bool sweep_negate_used = false;//tracks whether a negative freq sweep calculation has been used


static uint8_t digital[4];//stores digital output values
static float mix_lft = 0.f, mix_rght = 0.f;//left and right speaker

static uint32_t sample_acc = 0;//accumulates CPU/APU timing info for sample generation
static uint32_t sample_cycles = 0;//tracks the clock samples for audio sampling
static float sum_lft = 0.f, sum_rght = 0.f;
static float cap_lft = 0.f, cap_rght = 0.f;//checks capacitor state
static float charge_factor = 0.f;//capacitor charge and discharge

static SDL_AudioStream* stream = nullptr;//audio output stream
static float out_buffer[kChunkFrames * 2];//temporary storage for audio output
static int out_count = 0;//keeps track of output samples

static inline uint8_t R(uint16_t add){//reads the APU register
  return regs[add - 0xFF10];
}
static inline uint16_t sq1_freq(){
  return (uint16_t)(((R(0xFF14) & 7) << 8 ) | R(0xFF13));
} 
static inline uint16_t sq2_freq(){
  return (uint16_t)(((R(0xFF19) & 7) << 8 ) | R(0xFF18));
}
static inline uint16_t wave_freq(){ return (uint16_t)(((R(0xFF1E) & 7) << 8) | R(0xFF1D)); }

//Calculates how many GB clock cycles each APU channel waits for b4 advancing
static int32_t square_period(uint16_t freq){ return (2048 - freq) * 4; }//T = (2048 - f)*4
static int32_t wave_period(uint16_t freq){ return (2048 - freq) * 2; }//T = (2048 - f)*2
static int32_t noise_period(){
  uint8_t nr43 = R(0xFF22);//uses NR43 to control the noise generator
  int c = nr43 & 7;
  int32_t base = c ? c * 16 : 8;
  return base << (nr43 >> 4);
}

static void clock_lfsr(){//noise generation
  uint16_t x = (uint16_t)((noise.LFSR ^ (noise.LFSR >> 1)) & 1);
  noise.LFSR = (uint16_t)((noise.LFSR >> 1) | (x << 14));
  if(R(0xFF22) & 0x08) noise.LFSR = (uint16_t)((noise.LFSR & ~0x40) | (x << 6));
}

static void update_digital(){//generate channel outputs
  digital[0] = (sq1.enabled && sq1.dac) ? (uint8_t)(kDuty[R(0xFF11) >> 6][sq1.duty_pos] * sq1.volume):0;
  digital[1] = (sq2.enabled && sq2.dac) ? (uint8_t)(kDuty[R(0xFF16) >> 6][sq2.duty_pos] * sq2.volume):0;
  if(wav.enabled && wav.dac){
    uint8_t byte =  wave_RAM[wav.pos >> 1];
    uint8_t sample = (wav.pos & 1) ? (uint8_t)(byte & 0x0F) : (uint8_t)(byte >> 4);
    digital[2] = (uint8_t)(sample >> kWaveShift[(R(0xFF1C) >> 5)] & 3);
  }else{
    digital[2] = 0; 
  }
  digital[3] = (noise.enabled && noise.dac) ? (uint8_t)((~noise.LFSR & 1) * noise.volume):0;
}

static void recompute_mix(){
  update_digital();//updates the digital values
  if(!power){
    mix_lft = 0.f;
    mix_rght = 0.f;
    return;
  }
  bool dac[4] = {sq1.dac, sq2.dac, wav.dac, noise.dac};//checks if dacs are enabled
  uint8_t pan = R(0xFF25);//reads the stereo router register
  uint8_t vol = R(0xFF24);//read volume FF24 == NR50
  /*
    bits 4-6 -> left volume
    bits 0-2 -> right volume
   */
  float lft = 0.f, rght = 0.f;
  for(int i = 0; i < 4; i++){//loops through the channel
    float analog = dac[i] ? (digital[i] / 7.5f - 1.f) : 0.f;
    if(pan & (0x10 << i)) lft += analog;
    if(pan & (0x01 << i)) rght += analog;
  }
  mix_lft = lft * (float)(((vol >> 4) & 7) + 1)/8.f/4.f;//apply master volume
  mix_rght = rght * (float)((vol & 7) + 1)/8.f/4.f;//master volume
}

static void flush_audio(){
  if(stream){
    int queue = SDL_GetAudioStreamQueued(stream);
    if(queue < kMaxQueuedBytes) SDL_PutAudioStreamData(stream, out_buffer, out_count * 2 * (int)sizeof(float));
  }
  out_count = 0;
}

static void emit_sample(){
  //accumulating audio over time
  float left = sum_lft / (float)sample_cycles;
  float right = sum_rght/ (float)sample_cycles;
  //DC blocking filter
  float out_lft = left - cap_lft;
  float out_rght = right - cap_rght;
  //update capacitor state
  cap_lft = left - out_lft * charge_factor;
  cap_rght = right - out_rght * charge_factor;
  out_buffer[out_count * 2] = out_lft;
  out_buffer[out_count * 2+1] = out_rght;
  out_count++;
  sum_lft = 0.f;
  sum_rght = 0.f;
  sample_cycles = 0;
  //flush the buffer when full
  if(out_count == kChunkFrames) flush_audio();
}

//APU timing engine
static void run_cycles(uint32_t n){
  while(n > 0){
    uint32_t step = n;
    uint32_t toSample = (kCPUClock - sample_acc + kSampleRate - 1)/ kSampleRate;
    if(toSample < step) step = toSample;
    if((uint32_t)sq1.timer < step) step = (uint32_t)sq1.timer;
    if((uint32_t)sq2.timer < step) step = (uint32_t)sq2.timer;
    if((uint32_t)wav.timer < step) step = (uint32_t)wav.timer;
    if((uint32_t)noise.timer < step) step = (uint32_t)noise.timer;

    sum_lft += mix_lft * (float)step;
    sum_rght += mix_rght * (float)step;
    sample_cycles += step;
    sample_acc += step;
    //timers count down according to the cycles advanced
    sq1.timer -= (uint32_t)step;
    sq2.timer -= (uint32_t)step;
    wav.timer -= (uint32_t)step;
    noise.timer -= (uint32_t)step;

    bool changed = false;
    if(sq1.timer == 0){
      sq1.timer = square_period(sq1_freq());
      sq1.duty_pos = (uint8_t)((sq1.duty_pos + 1) & 7);
      changed = true;
    }
    if(sq2.timer == 0){
      sq2.timer = square_period(sq2_freq());
      sq2.duty_pos = (uint8_t)((sq2.duty_pos + 1) & 7);
      changed = true;
    }
    if(wav.timer == 0){
      wav.timer = wave_period(wave_freq());
      wav.pos = (uint8_t)((wav.pos + 1) & 31);
      changed = true;
    }
    if(noise.timer == 0){
      noise.timer = noise_period();
      if((R(0xFF22) >> 4) < 14) clock_lfsr();
      changed = true;
    }
    if(changed) recompute_mix();
    if(sample_acc >= kCPUClock){
      sample_acc -= kCPUClock;
      emit_sample();
    }
    n -= step;
  }
}

