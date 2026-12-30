#pragma once
#include <cstdint>
// Audio processing unit

class StateStream;
struct GameBoyColor;
struct SDL_AudioStream;

#define APU_DEBUG 1
#define APU_FORCE_TONE 0

class APU {
public:
  static constexpr uint32_t kSampleRate = 48000;
  static constexpr int kChunkFrames = 512;
  static constexpr uint32_t kCPUClock = 4194304;//the master clock;everything derives the timing from this

  explicit APU(GameBoyColor &gb) : gb(gb) {}
  ~APU() { shutdown(); }

  void init(bool is_CGB);      // intializes the audio processing unit
  void shutdown();             // releases the audio stream and cleans up
  void set_headless(bool on);
  void use_speaker(bool on);
  void tick(uint8_t cycles);   // advances the sound channels by CPU cycles
  void clock(uint8_t ticks) { core.pending = (uint16_t)(core.pending + ticks); }
  void begin_step() { core.pcm_mask[0] = core.pcm_mask[1] = 0xFF; }
  void div_event();            // clocks the APU frame sequencer
  void div_secondary_event();
  bool envelope_tick_pending() const { return core.pending_envelope_tick; }
  void delayed_envelope_tick();
  uint8_t read(uint16_t add);  // reads sound registers and wave RAM
  void write(uint16_t add, uint8_t val); // writes to sound registers and wave RAM
  void set_volume(float v);
  void rebuffer();
  void state(StateStream &s);
  void set_speed(int percent);
  void discard();

private:
  struct EnvelopeClock {
    bool locked = false;
    bool clock = false;
    bool should_lock = false;
  };

  struct SqChannel {
    uint16_t length = 0;
    uint8_t volume = 0;
    uint8_t env_countdown = 0;
    uint8_t duty_pos = 0;
    bool suppressed = false;
    uint16_t countdown = 0;
    uint16_t freq = 0;
    bool length_enabled = false;
    EnvelopeClock envelope;
    uint8_t delay = 0;
    bool did_tick = false;
    bool just_reloaded = false;
    bool clock_active = false;
    bool duty_output = false;
  };

  struct WaveCh {
    bool dac = false;
    uint16_t length = 0;
    uint8_t shift = 4;
    uint16_t freq = 0;
    bool length_enabled = false;
    uint16_t countdown = 0;
    uint8_t pos = 0;
    uint8_t sample_byte = 0;
    bool just_read = false;
    bool pulsed = false;
    uint8_t bugged_read = 0;
  };

  struct NoiseCh {
    uint16_t length = 0;
    uint8_t volume = 0;
    uint8_t env_countdown = 0;
    uint16_t LFSR = 0;//linear feedback shift register
    /*
      he most commonly used linear function of single bits is exclusive-or (XOR).
      Thus, an LFSR is most often a shift register whose input bit is driven by the XOR of some bits of the overall shift register value.
     */
    bool narrow = false;
    uint8_t countdown = 0;
    uint16_t counter = 0;
    bool length_enabled = false;
    uint8_t alignment = 0;
    bool sample = false;
    bool did_step = false;
    bool reloaded = false;
    uint8_t delayed_start = 0;
    EnvelopeClock envelope;
    bool counting = false;
    bool background_counting = false;
    bool stepped_in_narrow = false;
    bool bit7_before_step = false;
    bool started_without_dac = false;
    bool feedback_latch = false;
  };

  struct Core {
    bool power = false;
    uint16_t pending = 0;
    uint8_t out[4]{};
    bool active[4]{};
    uint8_t div_divider = 0;
    uint8_t lf_div = 0;
    uint8_t sweep_countdown = 0;
    uint8_t sweep_calc_countdown = 0;
    uint8_t sweep_reload_timer = 0;
    uint16_t sweep_addend = 0;
    uint16_t sweep_shadow = 0;
    bool unshifted_sweep = false;
    bool instant_sweep_done = false;
    uint8_t restart_hold = 0;
    uint16_t completed_addend = 0;
    SqChannel sq[2];
    WaveCh wave;
    NoiseCh noise;
    uint8_t skip_div_event = 0;
    uint8_t pcm_mask[2] = {0xFF, 0xFF};
    bool pending_envelope_tick = false;
  };

  bool cgb() const;
  bool upToCgbC() const;
  bool isCgbDE() const;
  bool doubleSpeed() const;
  uint8_t &io(uint8_t reg) { return regs[reg - 0x10]; }
  bool dacEnabled(int index);
  void setOutput(int index, uint8_t value);
  void squareSample(int index);
  void waveSample();
  void run();
  void powerOn();
  uint8_t readReg(uint8_t reg);
  void writeReg(uint8_t reg, uint8_t value);
  void writeSquare(int index, uint8_t reg, uint8_t value);
  void writeWaveTrigger(uint8_t value);
  void writeNoiseTrigger(uint8_t value);
  void tickSquareEnvelope(int index);
  void tickNoiseEnvelope();
  void nrx2Glitch(uint8_t &volume, uint8_t value, uint8_t old, uint8_t &countdown, EnvelopeClock &lock);
  void sweepDone();
  void triggerSweep();
  void sweepWriteGlitch(uint8_t value);
  void updateLfsr();
  bool lfsrFeedback();
  void shiftLfsr(bool high);
  void stepLfsr();
  void clockLfsr();
  uint8_t waveBusByte();
  void prepareNoiseStart();
  void writeNR43(uint8_t value);

  bool open_stream();
  uint32_t base_rate();
  int target_queue_bytes();
  void recompute_mix();
  void flush_audio();
  void emit_sample();

  GameBoyColor &gb;

  Core core;
  uint8_t regs[0x30]{};

  float mix_lft = 0.f, mix_rght = 0.f;//left and right speaker

  uint32_t sample_acc = 0;//accumulates CPU/APU timing info for sample generation
  uint32_t sample_cycles = 0;//tracks the clock samples for audio sampling
  float sum_lft = 0.f, sum_rght = 0.f;
  float cap_lft = 0.f, cap_rght = 0.f;//checks capacitor state
  float charge_factor = 0.f;//capacitor charge and discharge

  SDL_AudioStream *stream = nullptr; // audio output stream
  float master_gain = 1.0f;
  uint32_t cur_rate = kSampleRate; // samples per emulated secon right now
  int speed_percent = 100;
  bool aud_playing = false;//false while we r still filling in the cushion 
  float avg_queued = 0.f;//smoothed queue size , cuz SDL drains the queu in big steps
  uint32_t underruns = 0, drop = 0;//counters shown in the debug line
  float out_buffer[kChunkFrames * 2]{};//temporary storage for audio output
  int out_count = 0;//keeps track of output samples
  uint32_t dbg_samples = 0;
  uint32_t dbg_writes = 0;
  bool headless = false;
};
