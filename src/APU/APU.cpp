#include "APU.h"
#include "../Log/logger.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_audio.h>
#include "../MODEL/Model.h"
#include "../STATE/StateStream.h"
#include <cmath>
//#include <codecvt>
#include <cstdint>
#include <cstdio>
#include <cstring>//for C-string functions(strcpy, strlen) etc
#include <string>//for std::string

#define APU_DEBUG 1
#define APU_FORCE_TONE 0

static const uint32_t kCPUClock = 4194304;//the master clock;everything derives the timing from this
static const uint32_t kSampleRate = 48000;//output buffer rate
static const int kChunkFrames = 512;
static const int kBytesPerFrame = 2 * (int)sizeof(float);//one stereo float sample = 8 bytes
static const int kTargetQueueBytes = (int)(kSampleRate / 20) * kBytesPerFrame;// ~50 ms of audio we try to keep waiting in the queue (the cushion)
static const int kMaxQueuedBytes = kTargetQueueBytes * 4;//caps the audio at 76,800 bytes
static const float kMaxRateSkew = 0.01f; // helps keep queue near the target
static const int kPadFrames = (int)(kSampleRate * 30 / 1000);
static const float kSilence[kPadFrames * 2] = {};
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

static const int kWaveTrigDelay = 6;//dots between a trigger and the wave channel's first sample fetch
static const int kWaveWindow = 2;//DMG only lets the CPU touch wave RAM within this many dots after the channel fetched a sample
static const int kWaveCorruptWindow = 2;//retriggering when the channel is within this many dots of its NEXT wave RAM fetch corrupts wave RAM
static int32_t wave_age = 1000;//dots since the wave channel last fetched a sample (1000 = "a long time ago")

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

static SDL_AudioStream *stream = nullptr; // audio output stream
static float master_gain = 1.0f;
static uint32_t cur_rate = kSampleRate; // samples per emulated secon right now
static int speed_percent = 100;
static uint32_t base_rate() {
  return kSampleRate * 100u / (uint32_t)speed_percent;
}
static int target_queue_bytes(){
  return speed_percent < 100 ? kTargetQueueBytes * 2 : kTargetQueueBytes;
}
static bool aud_playing = false;//false while we r still filling in the cushion 
static float avg_queued = 0.f;//smoothed queue size , cuz SDL drains the queu in big steps
static uint32_t underruns = 0, drop = 0;//counters shown in the debug line
static float out_buffer[kChunkFrames * 2];//temporary storage for audio output
static int out_count = 0;//keeps track of output samples

#if APU_DEBUG
static uint32_t dbg_samples = 0;
static uint32_t dbg_writes = 0;
#endif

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
    digital[2] = (uint8_t)(sample >> kWaveShift[(R(0xFF1C) >> 5) & 3]);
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
  if (stream) {
    const int chunk_bytes = out_count * kBytesPerFrame;
    int queue = SDL_GetAudioStreamQueued(stream);
    if (aud_playing && queue == 0) {
      underruns++;
      if (SDL_PutAudioStreamData(stream, kSilence, (int)sizeof(kSilence)))
        queue += (int)sizeof(kSilence);
    }
    avg_queued += ((float)queue - avg_queued) * 0.05f;
    float err = ((float)target_queue_bytes() - avg_queued) / (float)target_queue_bytes();
    if (err > 1.f)
      err = 1.f;
    if (err < -1.f)
      err = -1.f;
    cur_rate = aud_playing
      ? (uint32_t)((float)base_rate() * (1.f + err * kMaxRateSkew))
      : base_rate();
    if (queue + chunk_bytes <= kMaxQueuedBytes) {
      if (!SDL_PutAudioStreamData(stream, out_buffer, chunk_bytes)) {
	 Log_ERROR(std::string("Audio submission failed: ") + SDL_GetError());
      }
      queue += chunk_bytes;
    } else {
      drop++;
    }
    if (!aud_playing && queue >= target_queue_bytes()) {
      SDL_ResumeAudioStreamDevice(stream);
      aud_playing = true;
      avg_queued = (float)queue;
    }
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
  if (out_lft > 1.f)
    out_lft = 1.f;
  else if (out_lft < -1.f)
    out_lft = -1.f;
  if (out_rght > 1.f)
    out_rght = 1.f;
  else if (out_rght < -1.f)
    out_rght = -1.f;
  out_buffer[out_count * 2] = out_lft;
  out_buffer[out_count * 2+1] = out_rght;
  out_count++;
  sum_lft = 0.f;
  sum_rght = 0.f;
  sample_cycles = 0;
#if APU_DEBUG
  if (++dbg_samples % kSampleRate == 0) {
    fprintf(stderr, "[APU] %u samples, %u reg_writes, queued=%d bytes, mix=%.3f/%.3f, rate=%u, underruns=%u, drops=%u\n", (unsigned)dbg_samples, (unsigned)dbg_writes, stream ? SDL_GetAudioStreamQueued(stream) : -1, mix_lft, mix_rght, (unsigned)cur_rate, (unsigned)underruns, (unsigned)drop);
  }
#endif
  //flush the buffer when full
  if(out_count == kChunkFrames) flush_audio();
}

//APU timing engine
static void run_cycles(uint32_t n){
  while(n > 0){
    uint32_t step = n;
    uint32_t toSample = (kCPUClock - sample_acc + cur_rate - 1)/ cur_rate;
    if(toSample < step) step = toSample;
    if((uint32_t)sq1.timer < step) step = (uint32_t)sq1.timer;
    if((uint32_t)sq2.timer < step) step = (uint32_t)sq2.timer;
    if((uint32_t)wav.timer < step) step = (uint32_t)wav.timer;
    if((uint32_t)noise.timer < step) step = (uint32_t)noise.timer;

    sum_lft += mix_lft * (float)step;
    sum_rght += mix_rght * (float)step;
    sample_cycles += step;
    wave_age += (int32_t)step;
    if (wave_age > 1000)
      wave_age = 1000;
    sample_acc += step * cur_rate;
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
      wave_age = 0;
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

static void LoadPowerUpState(){
  memset(regs, 0, sizeof(regs));//initialize sound registers
  memcpy(regs, kPowerUpRegs, sizeof(kPowerUpRegs));//copies data from one memory location to another
  memset(&sq1, 0, sizeof(sq1));//reset
  memset(&sq2, 0, sizeof(sq2));//reset
  memset(&wav, 0, sizeof(wav));//reset
  memset(&noise, 0, sizeof(noise)); // reset
  // initialize channel
  sq1.enabled = true;
  sq1.dac = true;
  sq1.env_timer = 8;
  sq1.timer = square_period(sq1_freq());
  //initialize remaining channels
  sq2.timer = square_period(sq2_freq());
  wav.timer = wave_period(wave_freq());
  noise.timer = noise_period();
  noise.LFSR = 0x7FFF;
  power = true;
  sweepEnabled = false;
  sweep_negate_used = false;
}

static bool headless = false;
void APU_SetHeadless(bool on){ headless = on; }

void APU_init(bool cgb) {
  cgb_mode = cgb;//checks the hardware model
  memset(wave_RAM, 0, sizeof(wave_RAM));
  LoadPowerUpState(); // initializes the sound hardware
  if(!(ModelGet().NR52 & 0x01))sq1.enabled = false;
  charge_factor = (float)std::pow(cgb ? 0.998943 : 0.999958,
                                  (double)kCPUClock / (double)kSampleRate);
  //reset audio timing
  sample_acc = 0;
  sample_cycles = 0;
  sum_lft = 0.f;
  sum_rght = 0.f;
  out_count = 0;
  cur_rate = base_rate();
  aud_playing = false;
  avg_queued = (float)kTargetQueueBytes;
  underruns = 0;
  drop = 0;
  recompute_mix();
  cap_lft = mix_lft;
  cap_rght = mix_rght;
  if (headless) {
    stream = nullptr;
    return;
  }
  SDL_AudioSpec spec{};//configure SDL audio
  spec.format = SDL_AUDIO_F32;//sample
  spec.channels = 2;
  spec.freq = (int)kSampleRate;//setting the sample rate
  stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                     nullptr, nullptr);
  if (!stream) {
    Log_WARN(std::string("could not open audio, running without sound") +
             SDL_GetError());
    return;
  }
  Log_INFO(std::string("audio stream opened: 48000 Hz stereo float"));
  SDL_SetAudioStreamGain(stream, master_gain);
#if APU_DEBUG
  fprintf(stderr, "[APU] init: cgb=%d stream=%s\n", (int)cgb, stream ? "OK" : "NULL");
#endif
#if APU_FORCE_TONE
  APU_write(0xFF26, 0x80);//power on
  APU_write(0xFF24, 0x77);//max vol on both sides
  APU_write(0xFF25, 0xFF);//all channels to both sides
  APU_write(0xFF11, 0x80);//50% duty
  APU_write(0xFF12, 0xF0);//volume 15, DAC on
  APU_write(0xFF13, 0x00);//frequency low
  APU_write(0xFF14, 0x87);//trigger, freq high
#endif
  Log_INFO("audio stream opened: 48000 Hz stereo float");
}

void APU_ShutDown() {//closes the audio stream
  if (stream) {
    SDL_DestroyAudioStream(stream);
    stream = nullptr;
  }
}

void APU_TICK(uint8_t cycles) { run_cycles(cycles); }

static void clock_length() {//once the clock length reaches 0, the channel stops
  if ((R(0xFF14) & 0x40) && sq1.length > 0 && --sq1.length == 0) {
    sq1.enabled = false;
  }
  if ((R(0xFF19) & 0x40) && sq2.length > 0 && --sq2.length == 0) {
    sq2.enabled = false;
  }
  if ((R(0xFF1E) & 0x40) && wav.length > 0 && --wav.length == 0) {
    wav.enabled = false;
  }
  if ((R(0xFF23) & 0x40) && noise.length > 0 && --noise.length == 0) {
    noise.enabled = false;
  }
}

static void en_step(uint8_t nrx2, uint8_t &volume, uint8_t &timer) {//volume controls
  uint8_t p = nrx2 & 7;//lower three bits represent the envelop period
  if (timer > 0 && --timer == 0) {
    timer = p ? p : 8;
    if (p) {
      if (nrx2 & 8) {
        if (volume < 15)
          volume++;

      } else if (volume > 0) {
	volume--;
      }
    }
  }
}

static uint16_t sweep_calc() {
  uint8_t nr10 = R(0xFF10);//nr10 is the sweep register
  uint16_t delta = (uint16_t)(sweep_shadow >> (nr10 & 7));//calculating the frequency change
  uint16_t res;
  if (nr10 & 0x08) {
    res = (uint16_t)(sweep_shadow - delta);//calculates the downward sweep
    sweep_negate_used = true;
  } else {
    res = (uint16_t)(sweep_shadow + delta);//calculates the upward seep
  }
  if (res > 2047)
    sq1.enabled = false;
  return res;
}


static void sweep_step() {
  if (sweepTimer > 0 && --sweepTimer == 0) {
    uint8_t p = (R(0xFF10) >> 4) & 7;
    sweepTimer = p ? p : 8;
    if (sweepEnabled && p) {
      uint16_t res = sweep_calc();
      if (res <= 2047 && (R(0xFF10) & 7)) {
        sweep_shadow = res;
        regs[0x03] = (uint8_t)(res & 0xFF);
        regs[0x04] = (uint8_t)((regs[0x04] & 0xF8) | (res >> 8));
	sweep_calc();
      }
    }
  }
}

void APU_div_event() {
  if (!power)
    return;
  if ((FrameStep & 1) == 0)
    clock_length();
  if (FrameStep == 2 || FrameStep == 6)//sweep control
    sweep_step();
  if (FrameStep == 7) {
    if (sq1.enabled) {//updates channel one's envelop
      en_step(R(0xFF12), sq1.volume, sq1.env_timer);
    }
    if (sq2.enabled) {
      en_step(R(0xFF17), sq2.volume, sq2.env_timer);
    }
    if (noise.enabled) {//updates channel 4's envelop
      en_step(R(0xFF21), noise.volume, noise.env_timer);
    }
  }
  /*
    he Game Boy Wave channel doesn't have the same volume envelope mechanism as the two pulse channels and noise channel. Its output level is controlled through NR32 instead.
   */
  FrameStep = (uint8_t)((FrameStep + 1) & 7);
  recompute_mix();
}

static inline bool WaveRamAccessible(){ return cgb_mode || wave_age < kWaveWindow; }

uint8_t APU_read(uint16_t address) {
  if (address >= 0xFF30 && address <= 0xFF3F) {
    uint8_t idx = (uint8_t)(address - 0xFF30);
    if (wav.enabled){
      if (!WaveRamAccessible())
        return 0xFF;
      idx = (uint8_t)(wav.pos >> 1);
    }
    return wave_RAM[idx];
  }
  if (cgb_mode && address == 0xFF76)//FF76 audio register
    return (uint8_t)(digital[0] | (digital[1] << 4));
  if (cgb_mode && address == 0xFF77)//cgb audio register
    return (uint8_t)(digital[2] | (digital[3] << 4));
  if (address < 0xFF10 || address > 0xFF26)
    return 0xFF;
  if (address == 0xFF26) {
    uint8_t status = (uint8_t)(0x70 | (power ? 0x80 : 0));
    if (sq1.enabled)
      status |= 0x01;
    if (sq2.enabled)
      status |= 0x02;
    if (wav.enabled)
      status |= 0x04;
    if (noise.enabled)
      status |= 0x08;
    return status;
  }
  return (uint8_t)(regs[address - 0xFF10] | kReadMask[address - 0xFF10]);
}

static bool nrx4_write(uint8_t value, bool LengthWasEnabled, uint16_t &length,
                       uint16_t max_length, bool& enabled) {
  bool lengthNow = (value & 0x40) != 0;
  bool nextStepSkipsLength = (FrameStep & 1) != 0;
  if (!LengthWasEnabled && lengthNow && nextStepSkipsLength && length > 0) {
    length--;
    if(length == 0 && !(value & 0x80)) enabled = false;
  }
  bool trig = (value & 0x80) != 0;
  if (trig && length == 0) {
    length = max_length;
    if (lengthNow && nextStepSkipsLength)
      length--;
  }
  return trig;
}

static void powerOFF() {
  memset(regs, 0, sizeof(regs));
  sq1.enabled = sq2.enabled = wav.enabled = noise.enabled = false;
  sq1.dac = sq2.dac = wav.dac = noise.dac = false;
  sweepEnabled = false;
  if (cgb_mode)
    sq1.length = sq2.length = wav.length = noise.length = 0;
  power = false;
}

static void powerON() {
  power = true;
  FrameStep = 0;
  sq1.duty_pos = 0;
  sq2.duty_pos = 0;
  wav.pos = 0;
}

void APU_write(uint16_t add, uint8_t value) {
#if APU_DEBUG
  dbg_writes++;
  if (dbg_writes <= 20) {
    fprintf(stderr, "[APU] write %04X = %02X\n", (unsigned)add, (unsigned)value);
  }
#endif
  //wave RAM writes to FF30 to FF3F
  if (add >= 0xFF30 && add <= 0xFF3F) {
    uint8_t idx = (uint8_t)(add - 0xFF30);
    if (wav.enabled) {
      if (!WaveRamAccessible())
        return;
      idx = (uint8_t)(wav.pos >> 1);
    }
    wave_RAM[idx] = value;
    return;
  }
  if (add == 0xFF26) { // NR52 APU power control
                       /*
			 when the APU is powered off, most sound registers become inaccissible for normal writes, and the sound generated circuitry stops operating
			*/
    bool on = (value & 0x80) != 0;
    if (power && !on)
      powerOFF();
    else if (!power && on)
      powerON();
    recompute_mix();
    return;
  }
  if(add < 0xFF10 || add > 0xFF25)return;
  if (!power){//prevents writes when APU is powered off
    const bool DMGlenReg =
        (add == 0xFF11 || add == 0xFF16 || add == 0xFF1B || add == 0xFF20);
    if (cgb_mode || !DMGlenReg)
      return;
    if (add == 0xFF11 || add == 0xFF16)
      value &= 0x3F;
  }
  switch (add) {
    //NR10 - FF10: Sweep
  case 0xFF10:
    if ((R(0xFF10) & 0x08) && !(value & 0x08) && sweep_negate_used)
      sq1.enabled = false;
    regs[0x00] = value;
    break;
    // NR11 - FF11 Duty and length
    /*
      length counter starts at:
      
      Length = 64 - (value & 0x3F)

     */
  case 0xFF11:
    regs[0x01] = value;
    sq1.length = (uint16_t)(64 - (value & 0x3F));
    break;
    //envelope and dac
  case 0xFF12:
    regs[0x02] = value;
    sq1.dac = (value & 0xF8) != 0;
    if (!sq1.dac)
      sq1.enabled = false;
    break;
    //Frequency low
  case 0xFF13:
    regs[0x03] = value;
    break;
    //frequency high and trigger
  case 0xFF14: {
    bool was = (R(0xFF14) & 0x40) != 0;
    regs[0x04] = value;
    if (nrx4_write(value, was, sq1.length, 64, sq1.enabled)) {
      sq1.enabled = sq1.dac;
      sq1.timer = square_period(sq1_freq());
      sq1.volume = (uint8_t)(R(0xFF12) >> 4);
      uint8_t env = R(0xFF12) & 7;
      sq1.env_timer = env ? env : 8;
      uint8_t sweep_period = (R(0xFF10) >> 4) & 7;
      sweep_shadow = sq1_freq();
      sweepTimer = sweep_period ? sweep_period : 8;
      sweepEnabled = sweep_period != 0 || (R(0xFF10) & 7) != 0;
      sweep_negate_used = false;
      if(R(0xFF10) & 7) sweep_calc();
    }
    break;
  }
    //Pulse without sweep
  case 0xFF16:
    regs[0x06] = value;
    sq2.length = (uint16_t)(64 - (value & 0x3F));
    break;
    //duty and length
  case 0xFF17:
    regs[0x07] = value;
    sq2.dac = (value & 0xF8) != 0;
    if (!sq2.dac)
      sq2.enabled = false;
    break;
    //envelope and dac
  case 0xFF18:
    regs[0x08] = value;
    break;
    //frequency low
  case 0xFF19: {
    bool was = (R(0xFF19) & 0x40) != 0;
    regs[0x09] = value;
    if (nrx4_write(value, was, sq2.length, 64, sq2.enabled)) {
      sq2.enabled = sq2.dac;
      sq2.timer = square_period(sq2_freq());
      sq2.volume = (uint8_t)(R(0xFF17) >> 4);
      uint8_t env = R(0xFF17) & 7;
      sq2.env_timer = env ? env : 8;
    }
    break;
  }
    //NR30 wave
  case 0xFF1A:
    regs[0x0A] = value;
    wav.dac = (value & 0x80) != 0;
    if (!wav.dac)
      wav.enabled = false;
    break;
  case 0xFF1B:
    regs[0x0B] = value;
    wav.length = (uint16_t)(256 - value);
    break;
  case 0xFF1C:
    regs[0x0C] = value;
    break;
  case 0xFF1D:
    regs[0x0D] = value;
    break;
  case 0xFF1E: {
    bool was = (R(0xFF1E) & 0x40) != 0;
    const bool wasPlayin = wav.enabled;
    const bool corrupt = !cgb_mode && wasPlayin && wav.timer <= kWaveCorruptWindow;
    regs[0x0E] = value;
    if (nrx4_write(value, was, wav.length, 256, wav.enabled)) {
      if (corrupt) {
        const unsigned off = (((unsigned)wav.pos + 1) >> 1) & 0xF;
        if (off < 4)
          wave_RAM[0] = wave_RAM[off];
        else
	  memcpy(wave_RAM, wave_RAM + (off & ~3u), 4);
      }
      wav.enabled = wav.dac;
      wav.timer = wave_period(wave_freq()) + kWaveTrigDelay;
      wav.pos = 0;
      wave_age = 1000;
    }
    break;
  }
  case 0xFF20:
    regs[0x10] = value;
    noise.length = (uint16_t)(64 - (value & 0x3F));
    break;
  case 0xFF21:
    regs[0x11] = value;
    noise.dac = (value & 0xF8) != 0;
    if (!noise.dac)
      noise.enabled = false;
    break;
  case 0xFF22:
    regs[0x12] = value;
    break;
  case 0xFF23: {
    bool was = (R(0xFF23) & 0x40) != 0;
    regs[0x13] = value;
    if (nrx4_write(value, was, noise.length, 64, noise.enabled)) {
      noise.enabled = noise.dac;
      noise.timer = noise_period();
      noise.LFSR = 0x7FFF;
      noise.volume = (uint8_t)(R(0xFF21) >> 4);
      uint8_t env = R(0xFF21) & 7;
      noise.env_timer = env ? env : 8;
    }
    break;
  }
  case 0xFF24:
    regs[0x14] = value;
    break;
  case 0xFF25:
    regs[0x15] = value;
    break;
  default:
    break;
  }
  recompute_mix();
}

void APU_SetVolume(float v) {
  master_gain = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
  if (stream) SDL_SetAudioStreamGain(stream, master_gain);
}


void APU_Rebuffer() {
  if (!stream) return;
  SDL_PauseAudioStreamDevice(stream);
  aud_playing = false;   
}


void APU_SetSpeed(int percent) {
  if (percent <= 0 || percent == speed_percent)
    return;
  speed_percent = percent;
  cur_rate = base_rate();
  APU_Discard();
}

void APU_Discard() {
  out_count = 0;
  if (!stream)
    return;
  SDL_PauseAudioStreamDevice(stream);
  SDL_ClearAudioStream(stream);
  aud_playing = false;
}

void APU_state(StateStream &s) {
  s.io(power);
  s.io(regs);
  s.io(wave_RAM);
  s.io(FrameStep, 0, 7);

  for (SqChannel *c : {&sq1, &sq2}) {
    s.io(c->enabled);
    s.io(c->dac);
    s.io(c->timer, 0, INT32_MAX);
    s.io(c->duty_pos, 0, 7);
    s.io(c->length);
    s.io(c->volume, 0, 15);
    s.io(c->env_timer);
  }
  s.io(wav.enabled);
  s.io(wav.dac);
  s.io(wav.timer, 0, INT32_MAX);
  s.io(wav.pos, 0, 31);
  s.io(wav.length);
  s.io(wav.volume);
  s.io(wav.env_timer);
  s.io(noise.enabled);
  s.io(noise.dac);
  s.io(noise.timer, 0, INT32_MAX);
  s.io(noise.LFSR);
  s.io(noise.length);
  s.io(noise.volume, 0, 15);
  s.io(noise.env_timer);

  s.io(wave_age);
  s.io(sweepEnabled);
  s.io(sweepTimer);
  s.io(sweep_shadow);
  s.io(sweep_negate_used);
  s.io(digital);
  s.io(mix_lft);
  s.io(mix_rght);
  s.io(sample_acc, 0, kCPUClock - 1);
  s.io(sample_cycles);
  s.io(sum_lft);
  s.io(sum_rght);
  s.io(cap_lft);
  s.io(cap_rght);
}
