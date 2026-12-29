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

  explicit APU(GameBoyColor &gb) : gb(gb) {}
  ~APU() { shutdown(); }

  void init(bool is_CGB);      // intializes the audio processing unit
  void shutdown();             // releases the audio stream and cleans up
  void set_headless(bool on);
  void use_speaker(bool on);
  void tick(uint8_t cycles);   // advances the sound channels by CPU cycles
  void div_event();            // clocks the APU frame sequencer
  uint8_t read(uint16_t add);  // reads sound registers and wave RAM
  void write(uint16_t add, uint8_t val); // writes to sound registers and wave RAM
  void set_volume(float v);
  void rebuffer();
  void state(StateStream &s);
  void set_speed(int percent);
  void discard();

private:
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

  bool open_stream();
  uint32_t base_rate();
  int target_queue_bytes();
  uint8_t R(uint16_t add);
  uint16_t sq1_freq();
  uint16_t sq2_freq();
  uint16_t wave_freq();
  int32_t noise_period();
  void clock_lfsr();
  void update_digital();
  void recompute_mix();
  void flush_audio();
  void emit_sample();
  void run_cycles(uint32_t n);
  void LoadPowerUpState();
  void clock_length();
  uint16_t sweep_calc();
  void sweep_step();
  bool WaveRamAccessible();
  bool nrx4_write(uint8_t value, bool LengthWasEnabled, uint16_t &length,
                  uint16_t max_length, bool &enabled);
  void powerOFF();
  void powerON();

  GameBoyColor &gb;

  int32_t wave_age = 1000;//dots since the wave channel last fetched a sample (1000 = "a long time ago")

  bool cgb_mode = false;
  bool power = true;
  uint8_t regs[0x17]{};
  uint8_t wave_RAM[16]{};
  uint8_t FrameStep = 0;

  SqChannel sq1{}, sq2{};
  WaveCh wav{};
  NoiseCh noise{};

  //all the sweeps: CH1's pitch-bend mechanism
  //channel 1 freq variables
  bool sweepEnabled = false;//bit 7 of 0xFF10
  uint8_t sweepTimer = 0;
  uint16_t sweep_shadow = 0;//helps calculate next freq without modifying the current one
  bool sweep_negate_used = false;//tracks whether a negative freq sweep calculation has been used


  uint8_t digital[4]{};//stores digital output values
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
