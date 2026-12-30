#include "APU.h"
#include "../CORE/GameBoyColor.h"
#include "../Log/logger.h"
#include "../MODEL/Model.h"
#include "../STATE/StateStream.h"
#include <cmath>
//#include <codecvt>
#include <cstdint>
#include <cstdio>
#include <cstring>//for C-string functions(strcpy, strlen) etc
#include <string>//for std::string


static const uint32_t kSampleRate = APU::kSampleRate;

namespace {
enum : uint8_t {
  NR10 = 0x10, NR11, NR12, NR13, NR14,
  NR21 = 0x16, NR22, NR23, NR24,
  NR30 = 0x1A, NR31, NR32, NR33, NR34,
  NR41 = 0x20, NR42, NR43, NR44,
  NR50 = 0x24, NR51, NR52,
  WAVE_RAM = 0x30,
};
enum : uint8_t { kSkipInactive, kSkipSkipped, kSkipNext };
}

static const uint8_t kDuty[4][8] = {//square wave duty look up
  {0, 0, 0, 0, 0, 0, 0, 1},
  {1, 0, 0, 0, 0, 0, 0, 1},
  {1, 0, 0, 0, 0, 1, 1, 1},
  {0, 1, 1, 1, 1, 1, 1, 0},
};

static const uint8_t kWaveShift[4] = {//Maps channel 3 volume setting
  4, 0, 1, 2//4->mute, 0 -> full, 1->half, 2->quarter
};

static const uint8_t kReadMask[0x17] = {//defines which bits are readable when the CPU reads back from each APU register
  0x80, 0x3F, 0x00, 0xFF, 0xBF,
  0xFF, 0x3F, 0x00, 0xFF, 0xBF,
  0x7F, 0xFF, 0x9F, 0xFF, 0xBF,
  0xFF, 0xFF, 0x00, 0x00, 0xBF,
  0x00, 0x00, 0x70,
};

static const uint8_t kPowerUpRegs[0x16] = {//APU register states at power-on
  0x80, 0xBF, 0xF3, 0xFF, 0xBF,
  0x00, 0x3F, 0x00, 0xFF, 0xBF,
  0x7F, 0xFF, 0x9F, 0xFF, 0xBF,
  0x00, 0xFF, 0x00, 0x00, 0xBF,
  0x77, 0xF3,
};

static const uint8_t kGlitchLowHigh[64] = {
  0x00, 0x01, 0x01, 0x21, 0x02, 0x21, 0x00, 0x00,
  0x03, 0x00, 0x21, 0x01, 0x04, 0x04, 0x00, 0x00,
  0x05, 0x01, 0x00, 0x01, 0x04, 0x21, 0x00, 0x00,
  0x03, 0x05, 0x05, 0x00, 0x01, 0x01, 0x00, 0x00,
  0x05, 0x01, 0x01, 0x21, 0x00, 0x01, 0x00, 0x00,
  0x05, 0x05, 0x21, 0x01, 0x05, 0x00, 0x00, 0x00,
  0x05, 0x01, 0x05, 0x01, 0x05, 0x01, 0x00, 0x00,
  0x03, 0x05, 0x05, 0x05, 0x05, 0x05, 0x00, 0x00,
};
static const uint8_t kGlitchHighLow[64] = {
  0x00, 0x27, 0x26, 0x37, 0x21, 0x38, 0x01, 0x01,
  0x01, 0x00, 0x38, 0x21, 0x21, 0x21, 0x01, 0x01,
  0x01, 0x27, 0x00, 0x28, 0x21, 0x38, 0x01, 0x01,
  0x01, 0x02, 0x01, 0x00, 0x31, 0x21, 0x01, 0x01,
  0x06, 0x28, 0x28, 0x38, 0x00, 0x27, 0x01, 0x01,
  0x01, 0x03, 0x38, 0x21, 0x01, 0x00, 0x01, 0x01,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
static const uint8_t kGlitchCgbE[64] = {
  0x00, 0x00, 0x04, 0x02, 0x02, 0x02, 0x00, 0x00,
  0x00, 0x00, 0x02, 0x04, 0x02, 0x02, 0x00, 0x00,
  0x01, 0x02, 0x00, 0x01, 0x05, 0x03, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x02, 0x02, 0x00, 0x00,
  0x00, 0x02, 0x02, 0x02, 0x00, 0x00, 0x00, 0x00,
  0x06, 0x00, 0x02, 0x02, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

template <class Clock>
static void setEnvelopeClock(Clock &lock, bool value, bool up, uint8_t volume) {
  if (lock.clock == value)
    return;
  if (value) {
    lock.clock = true;
    lock.should_lock = (volume == 0xF && up) || (volume == 0x0 && !up);
  } else {
    lock.clock = false;
    lock.locked = lock.locked || lock.should_lock;
  }
}

template <class Clock>
static void envelopeGlitchStep(uint8_t &volume, uint8_t value, uint8_t old, uint8_t &countdown, Clock &lock) {
  if (lock.clock)
    countdown = value & 7;
  bool step = (value & 7) && !(old & 7) && !lock.locked;
  const bool invert = (value & 8) ^ (old & 8);
  if ((value & 0xF) == 8 && (old & 0xF) == 8 && !lock.locked)
    step = true;
  if (invert) {
    if (value & 8) {
      if (!(old & 7) && !lock.locked)
        volume ^= 0xF;
      else
        volume = (uint8_t)((0xE - volume) & 0xF);
      step = false;
    } else {
      volume = (uint8_t)((0x10 - volume) & 0xF);
    }
  }
  if (step) {
    if (value & 8)
      volume++;
    else
      volume--;
    volume &= 0xF;
  } else if (!(value & 7) && lock.clock) {
    setEnvelopeClock(lock, false, false, 0);
  }
}

bool APU::cgb() const { return gb.model().CGB_Hardware; }
bool APU::upToCgbC() const { return gb.model().id <= HwModel::CGB; }
bool APU::isCgbDE() const { return gb.model().id == HwModel::CGBD || gb.model().id == HwModel::CGBE; }
bool APU::doubleSpeed() const { return gb.bus.double_speed(); }

bool APU::dacEnabled(int index) {
  switch (index) {
  case 0: return (io(NR12) & 0xF8) != 0;
  case 1: return (io(NR22) & 0xF8) != 0;
  case 2: return core.wave.dac;
  default: return (io(NR42) & 0xF8) != 0;
  }
}

void APU::setOutput(int index, uint8_t value) {
  if (value == 0 && core.out[index] == 0)
    return;
  if (dacEnabled(index))
    core.out[index] = value;
}

void APU::squareSample(int index) {
  SqChannel &c = core.sq[index];
  if (c.suppressed)
    return;
  const uint8_t duty = io(index == 0 ? NR11 : NR21) >> 6;
  const bool high = !cgb() ? c.duty_output : kDuty[duty][c.duty_pos] != 0;
  setOutput(index, high ? c.volume : 0);
}

void APU::waveSample() {
  const uint8_t sample = (core.wave.pos & 1) ? (uint8_t)(core.wave.sample_byte & 0x0F)
                                             : (uint8_t)(core.wave.sample_byte >> 4);
  setOutput(2, (uint8_t)(sample >> core.wave.shift));
}

void APU::nrx2Glitch(uint8_t &volume, uint8_t value, uint8_t old, uint8_t &countdown, EnvelopeClock &lock) {
  if (upToCgbC()) {
    envelopeGlitchStep(volume, 0xFF, old, countdown, lock);
    envelopeGlitchStep(volume, value, 0xFF, countdown, lock);
  } else {
    envelopeGlitchStep(volume, value, old, countdown, lock);
  }
}

void APU::tickSquareEnvelope(int index) {
  SqChannel &c = core.sq[index];
  setEnvelopeClock(c.envelope, false, false, 0);
  if (c.envelope.locked)
    return;
  const uint8_t nrx2 = io(index == 0 ? NR12 : NR22);
  if (!(nrx2 & 7))
    return;
  if (doubleSpeed()) {
    if (index == 0) {
      core.pcm_mask[0] &= (uint8_t)(c.volume | 0xF1);
    } else {
      uint8_t mask = 0x3F;
      if (gb.model().id == HwModel::CGB0 && c.volume == 1 && (io(NR22) & 8))
        mask = 0x1F;
      core.pcm_mask[0] &= (uint8_t)((c.volume << 4) | mask);
    }
  }
  if (nrx2 & 8)
    c.volume++;
  else
    c.volume--;
  if (core.active[index])
    squareSample(index);
}

void APU::tickNoiseEnvelope() {
  NoiseCh &n = core.noise;
  setEnvelopeClock(n.envelope, false, false, 0);
  if (n.envelope.locked)
    return;
  const uint8_t nr42 = io(NR42);
  if (!(nr42 & 7))
    return;
  if (doubleSpeed())
    core.pcm_mask[1] &= (uint8_t)((n.volume << 4) | 0x1F);
  if (nr42 & 8)
    n.volume++;
  else
    n.volume--;
  if (core.active[3])
    setOutput(3, (n.LFSR & 1) ? n.volume : 0);
}

void APU::sweepDone() {
  if (core.restart_hold == 0)
    core.sweep_shadow = core.sq[0].freq;
  if (io(NR10) & 8)
    core.sweep_addend ^= 0x7FF;
  if (core.sweep_shadow + core.sweep_addend > 0x7FF && !(io(NR10) & 8)) {
    core.active[0] = false;
    setOutput(0, 0);
  }
  core.completed_addend = core.sweep_addend;
}

void APU::triggerSweep() {
  if (!(io(NR10) & 0x70) || core.sweep_countdown != 7)
    return;
  if (io(NR10) & 0x07) {
    core.sq[0].freq = (uint16_t)((core.sweep_addend + core.sweep_shadow + ((io(NR10) & 0x8) ? 1 : 0)) & 0x7FF);
  }
  if (core.restart_hold == 0)
    core.sweep_addend = (uint16_t)(core.sq[0].freq >> (io(NR10) & 7));
  core.sweep_calc_countdown = io(NR10) & 0x7;
  core.sweep_reload_timer = (uint8_t)(1 + core.lf_div);
  if (!doubleSpeed() && gb.timer.writing_div())
    core.sweep_reload_timer = 1;
  core.unshifted_sweep = !(io(NR10) & 0x7);
  core.sweep_countdown = (uint8_t)(((io(NR10) >> 4) & 7) ^ 7);
  if (core.sweep_calc_countdown == 0)
    core.instant_sweep_done = true;
}

void APU::delayed_envelope_tick() {
  core.pending_envelope_tick = false;
  if (!core.power)
    return;
  run();
  core.pcm_mask[0] = core.pcm_mask[1] = 0xFF;
  for (int i = 0; i < 2; i++)
    if (core.sq[i].envelope.clock)
      tickSquareEnvelope(i);
  if (core.noise.envelope.clock)
    tickNoiseEnvelope();
  recompute_mix();
}

void APU::div_event() {
  run();
  core.pcm_mask[0] = core.pcm_mask[1] = 0xFF;
  if (!core.power)
    return;
  if (core.skip_div_event == kSkipNext) {
    core.skip_div_event = kSkipSkipped;
    return;
  }
  if (core.skip_div_event == kSkipSkipped)
    core.skip_div_event = kSkipInactive;
  else
    core.div_divider++;

  if ((core.div_divider & 7) == 7) {
    for (int i = 0; i < 2; i++)
      if (!core.sq[i].envelope.clock)
        core.sq[i].env_countdown = (uint8_t)((core.sq[i].env_countdown - 1) & 7);
    if (!core.noise.envelope.clock)
      core.noise.env_countdown = (uint8_t)((core.noise.env_countdown - 1) & 7);
  }

  if (doubleSpeed() && isCgbDE()) {
    core.pending_envelope_tick = true;
  } else {
    for (int i = 0; i < 2; i++)
      if (core.sq[i].envelope.clock)
        tickSquareEnvelope(i);
    if (core.noise.envelope.clock)
      tickNoiseEnvelope();
  }

  if (core.div_divider & 1) {
    for (int i = 0; i < 2; i++) {
      SqChannel &c = core.sq[i];
      if (c.length_enabled && c.length && !--c.length) {
        core.active[i] = false;
        setOutput(i, 0);
      }
    }
    if (core.wave.length_enabled && core.wave.length && !--core.wave.length) {
      core.active[2] = false;
      setOutput(2, 0);
    }
    if (core.noise.length_enabled && core.noise.length && !--core.noise.length) {
      core.active[3] = false;
      setOutput(3, 0);
    }
  }

  if ((core.div_divider & 3) == 3) {
    core.sweep_countdown = (uint8_t)((core.sweep_countdown + 1) & 7);
    triggerSweep();
  }
  recompute_mix();
}

void APU::div_secondary_event() {
  run();
  core.pcm_mask[0] = core.pcm_mask[1] = 0xFF;
  if (!core.power)
    return;
  for (int i = 0; i < 2; i++) {
    SqChannel &c = core.sq[i];
    const uint8_t nrx2 = io(i == 0 ? NR12 : NR22);
    if (core.active[i] && c.env_countdown == 0) {
      c.env_countdown = nrx2 & 7;
      setEnvelopeClock(c.envelope, c.env_countdown != 0, (nrx2 & 8) != 0, c.volume);
    }
  }
  if (core.active[3] && core.noise.env_countdown == 0) {
    core.noise.env_countdown = io(NR42) & 7;
    setEnvelopeClock(core.noise.envelope, core.noise.env_countdown != 0, (io(NR42) & 8) != 0, core.noise.volume);
  }
}

void APU::updateLfsr() {
  core.noise.sample = core.noise.LFSR & 1;
  if (core.active[3])
    setOutput(3, core.noise.sample ? core.noise.volume : 0);
}

bool APU::lfsrFeedback() {
  return (core.noise.LFSR ^ (core.noise.LFSR >> 1) ^ 1) & 1;
}

void APU::shiftLfsr(bool high) {
  NoiseCh &n = core.noise;
  n.bit7_before_step = (n.LFSR & 0x80) != 0;
  const uint16_t mask = n.narrow ? 0x4040 : 0x4000;
  n.LFSR >>= 1;
  if (high)
    n.LFSR |= mask;
  else
    n.LFSR &= (uint16_t)~mask;
  updateLfsr();
  n.stepped_in_narrow = n.narrow;
}

void APU::stepLfsr() { shiftLfsr(lfsrFeedback()); }

void APU::clockLfsr() {
  shiftLfsr(!cgb() ? core.noise.feedback_latch : lfsrFeedback());
}

uint8_t APU::waveBusByte() {
  if (!cgb() && !core.active[2] && core.wave.dac && core.wave.pulsed)
    return 0xFF;
  return io((uint8_t)(WAVE_RAM + (gb.cpu.regs().PC & 0xF)));
}

void APU::run() {
  uint16_t cycles = core.pending;
  core.pending = 0;
  if (!cycles)
    return;

  if (core.wave.bugged_read) {
    uint16_t left = cycles;
    while (left) {
      left--;
      if (--core.wave.bugged_read == 0) {
        core.wave.sample_byte = waveBusByte();
        if (core.active[2])
          waveSample();
        break;
      }
    }
  }

  bool start_noise = false;
  if (!gb.cpu.is_stopped() || cgb()) {
    NoiseCh &n = core.noise;
    if (n.delayed_start) {
      if (n.delayed_start == cycles) {
        n.delayed_start = 0;
        start_noise = true;
      } else if (n.delayed_start > cycles) {
        n.delayed_start = (uint8_t)(n.delayed_start - cycles);
      } else {
        cycles = (uint16_t)(cycles - n.delayed_start);
        core.pending = n.delayed_start;
        run();
      }
    }
    core.lf_div ^= cycles & 1;
    n.alignment = (uint8_t)(n.alignment + cycles);

    unsigned sweep_cycles = cycles / 2;
    if ((cycles & 1) && !core.lf_div)
      sweep_cycles++;

    if (core.sweep_reload_timer > sweep_cycles) {
      core.sweep_reload_timer = (uint8_t)(core.sweep_reload_timer - sweep_cycles);
      sweep_cycles = 0;
    } else {
      if (core.sweep_reload_timer && !core.sweep_calc_countdown && core.instant_sweep_done)
        sweepDone();
      core.instant_sweep_done = false;
      sweep_cycles -= core.sweep_reload_timer;
      core.sweep_reload_timer = 0;
    }

    if (core.sweep_calc_countdown && ((io(NR10) & 7) || core.unshifted_sweep)) {
      if (core.sweep_calc_countdown > sweep_cycles) {
        core.sweep_calc_countdown = (uint8_t)(core.sweep_calc_countdown - sweep_cycles);
      } else {
        core.sweep_calc_countdown = 0;
        sweepDone();
      }
    }

    if (core.restart_hold)
      core.restart_hold = core.restart_hold > cycles ? (uint8_t)(core.restart_hold - cycles) : 0;

    for (int i = 0; i < 2; i++) {
      SqChannel &c = core.sq[i];
      if (!core.active[i] && !(!cgb() && c.clock_active))
        continue;
      uint16_t left = cycles;
      if (c.delay)
        c.delay = c.delay < left ? 0 : (uint8_t)(c.delay - left);
      while (left > c.countdown) {
        left = (uint16_t)(left - (c.countdown + 1));
        c.countdown = (uint16_t)((c.freq ^ 0x7FF) * 2 + 1);
        c.duty_pos = (uint8_t)((c.duty_pos + 1) & 7);
        const uint8_t duty = io(i == 0 ? NR11 : NR21) >> 6;
        c.duty_output = kDuty[duty][c.duty_pos] != 0;
        c.suppressed = false;
        if (left == 0 && core.out[i] == 0)
          core.pcm_mask[0] &= i == 0 ? 0xF0 : 0x0F;
        c.did_tick = true;
        if (core.active[i])
          squareSample(i);
      }
      c.just_reloaded = left == 0;
      if (left)
        c.countdown = (uint16_t)(c.countdown - left);
    }

    WaveCh &w = core.wave;
    w.just_read = false;
    if (core.active[2]) {
      uint16_t left = cycles;
      while (left > w.countdown) {
        left = (uint16_t)(left - (w.countdown + 1));
        w.countdown = w.freq ^ 0x7FF;
        w.pos = (uint8_t)((w.pos + 1) & 0x1F);
        w.sample_byte = io((uint8_t)(WAVE_RAM + (w.pos >> 1)));
        waveSample();
        w.just_read = true;
      }
      if (left) {
        w.countdown = (uint16_t)(w.countdown - left);
        w.just_read = false;
      }
    } else if (w.dac && w.pulsed) {
      uint16_t left = cycles;
      while (left > w.countdown) {
        left = (uint16_t)(left - (w.countdown + 1));
        w.countdown = w.freq ^ 0x7FF;
        if (left)
          w.sample_byte = waveBusByte();
        else
          w.bugged_read = 1;
      }
      if (left)
        w.countdown = (uint16_t)(w.countdown - left);
      if (w.countdown == 0)
        w.bugged_read = 2;
    }

    if (n.counting || n.background_counting) {
      uint16_t left = cycles;
      uint8_t divisor = (uint8_t)((io(NR43) & 0x07) << 2);
      if (!divisor)
        divisor = 2;
      if (n.countdown == 0)
        n.countdown = divisor;
      while (left >= n.countdown) {
        left = (uint16_t)(left - n.countdown);
        n.countdown = divisor;
        const uint16_t mask = (uint16_t)(1 << (io(NR43) >> 4));
        const bool old_bit = n.counter & mask;
        n.counter = (uint16_t)((n.counter + 1) & 0x3FFF);
        n.did_step = true;
        const bool new_bit = n.counter & mask;
        if (!cgb() && old_bit && !new_bit && core.active[3])
          n.feedback_latch = lfsrFeedback();
        if (new_bit && !old_bit && core.active[3]) {
          if (left == 0 && core.out[3] == 0 && !doubleSpeed())
            core.pcm_mask[1] &= 0x0F;
          clockLfsr();
        }
      }
      if (left) {
        if (n.counting || n.background_counting) {
          n.countdown = (uint8_t)(n.countdown - left);
          n.reloaded = false;
        }
      } else {
        n.reloaded = true;
      }
    }
  }

  if (start_noise)
    writeReg(NR44, (uint8_t)(io(NR44) | 0x80));
}

void APU::powerOn() {
  core = Core{};
  core.lf_div = 1;
  core.wave.shift = 4;
  if (gb.timer.div() & (doubleSpeed() ? 0x2000 : 0x1000)) {
    core.skip_div_event = kSkipNext;
    core.div_divider = 1;
  }
  core.sq[0].countdown = core.sq[1].countdown = 0xFFFF;
}

uint8_t APU::readReg(uint8_t reg) {
  run();
  if (reg == NR52) {
    uint8_t value = 0x70;
    for (int i = 0; i < 4; i++)
      if (core.active[i])
        value |= (uint8_t)(1 << i);
    if (core.power)
      value |= 0x80;
    return value;
  }
  if (reg >= WAVE_RAM) {
    if (core.active[2]) {
      if (!cgb() && !core.wave.just_read)
        return 0xFF;
      reg = (uint8_t)(WAVE_RAM + core.wave.pos / 2);
    }
    return io(reg);
  }
  if (reg > NR52)
    return 0xFF;
  return (uint8_t)(io(reg) | kReadMask[reg - NR10]);
}

void APU::sweepWriteGlitch(uint8_t value) {
  if (upToCgbC()) {
    if (core.sweep_reload_timer == 1 && !core.lf_div) {
      if (doubleSpeed()) {
        static const uint8_t corruption[8] = {7, 7, 5, 7, 3, 3, 5, 7};
        core.sweep_calc_countdown = corruption[core.sweep_calc_countdown & 7];
      }
    } else if (core.sweep_reload_timer > 1) {
      if (doubleSpeed())
        core.sweep_calc_countdown = value & 7;
    } else if (core.sweep_calc_countdown) {
      bool zombie = false;
      if (!(io(NR10) & 7))
        zombie = core.lf_div ^ (doubleSpeed() ? 1 : 0);
      else if (doubleSpeed() && core.sweep_calc_countdown == 1)
        zombie = true;
      if (zombie) {
        core.sweep_calc_countdown--;
        if (core.sweep_calc_countdown <= 1) {
          core.sweep_calc_countdown = 0;
          sweepDone();
        }
      }
    }
  } else {
    if (core.sweep_reload_timer == 2) {
      core.sweep_calc_countdown = value & 0x7;
      if (!core.sweep_calc_countdown)
        core.sweep_reload_timer = 0;
    }
    if ((value & 7) && !(io(NR10) & 7) && !core.lf_div && core.sweep_calc_countdown > 1) {
      core.sweep_calc_countdown--;
      if (!core.sweep_calc_countdown)
        sweepDone();
    }
  }
}

void APU::prepareNoiseStart() {
  NoiseCh &n = core.noise;
  if (!cgb())
    n.feedback_latch = false;
  const bool ds = doubleSpeed();
  n.counting = (io(NR42) & 0xF8) != 0;
  const bool was_without_dac = n.started_without_dac;
  n.started_without_dac = !n.counting;
  unsigned divisor = io(NR43) & 0x07;
  const bool was_background = n.background_counting;
  n.background_counting = true;
  bool instant_step = false;
  bool div1_glitch = false;
  const bool active = core.active[3];

  if (divisor > 1 && n.countdown == 1) {
    n.counter = (uint16_t)((n.counter + 1) & 0x3FFF);
  } else if (divisor > 1 && n.countdown == 2 && active && upToCgbC() && ds) {
    n.counter = (uint16_t)((n.counter + 1) & 0x3FFF);
  } else if (n.countdown == 2 && (n.alignment & 3) == 0 && active) {
    if (divisor == 0) {
      divisor = 8;
    } else if (divisor == 1) {
      if (!n.did_step)
        div1_glitch = true;
      const uint16_t mask = (uint16_t)(1 << (io(NR43) >> 4));
      const bool old_bit = n.counter & mask;
      n.counter = (uint16_t)((n.counter + 1) & 0x3FFF);
      const bool new_bit = n.counter & mask;
      if (new_bit && !old_bit)
        instant_step = true;
    }
  }
  int countdown = divisor == 0 ? 6 : (int)divisor * 4 + 6;
  if (n.alignment & 1) {
    if (!divisor) {
      if (upToCgbC())
        countdown++;
      else if (was_background)
        countdown--;
      else
        countdown++;
    } else if (n.alignment & 2) {
      if (divisor == 1 && !active)
        countdown++;
      else
        countdown -= 3;
    } else {
      countdown--;
      if (divisor == 1 && active)
        countdown -= 4;
    }
  } else if (divisor) {
    if (n.alignment & 2) {
      if (ds && upToCgbC() && divisor == 1)
        countdown += 2;
      else
        countdown -= 2;
    } else if (divisor > 1 && (!ds || !upToCgbC())) {
      countdown -= 4;
    } else if (divisor == 1 && active && !(io(NR43) & 0xf0)) {
      countdown -= 4;
    }
  } else if (ds && upToCgbC()) {
    countdown += 2;
  }

  if (divisor > 1) {
    if (!n.counting && !(n.alignment & 3))
      countdown += 4;
  } else if (was_background && !active && !(n.alignment & 3)) {
    if (divisor == 0) {
      if (was_without_dac)
        countdown += 28;
    } else {
      countdown -= 4;
    }
  }

  if (!divisor && upToCgbC() && was_background && !active && ds)
    countdown--;
  if (div1_glitch)
    countdown -= 4;
  n.countdown = (uint8_t)countdown;

  if (!divisor && active && (n.alignment & 3) == 3)
    n.LFSR = 0x0055;
  else
    n.LFSR = 0;
  if (instant_step)
    stepLfsr();
}

void APU::writeNR43(uint8_t value) {
  NoiseCh &n = core.noise;
  const bool old_narrow = n.narrow;
  n.narrow = (value & 8) != 0;
  const uint8_t old = io(NR43);
  io(NR43) = value;
  if ((old & 0xF0) == (value & 0xF0))
    return;

  const HwModel id = gb.model().id;
  uint16_t effective = n.counter;
  if (upToCgbC() && n.reloaded)
    effective |= (uint16_t)((effective - 1) & 0x3FFF);
  const bool old_bit = (effective >> (old >> 4)) & 1;
  const uint8_t glitch_value = (uint8_t)((old & 0x7F) | (value & 0x80));
  const bool glitch_bit = (effective >> (glitch_value >> 4)) & 1;
  const bool new_bit = (effective >> (value >> 4)) & 1;
  bool force_glitch = false;

  if (!cgb() && old_bit && !glitch_bit)
    n.feedback_latch = lfsrFeedback();

  if (id == HwModel::CGBD && new_bit && glitch_bit && old_bit && ((old ^ value) & 0x70))
    force_glitch = true;

  if ((old_bit == new_bit && new_bit != glitch_bit) || force_glitch) {
    if (new_bit) {
      if (id == HwModel::CGBE) {
        if (!(value & 0x80)) {
          stepLfsr();
        } else {
          const uint8_t t1 = (old >> 4) & 7;
          const uint8_t t2 = (value >> 4) & 7;
          if ((t1 ^ 7) + t2 > 7 || ((t1 ^ 7) & t2)) {
            n.LFSR &= (uint16_t)~0x80;
            n.LFSR |= (n.LFSR >> 1) & 0x80;
            if ((t1 == 0 || t1 == 4) && t2 == 3) {
              n.LFSR &= (uint16_t)((n.LFSR >> 1) | 0x545);
              updateLfsr();
            } else if (t1 == 2 && t2 == 3) {
              uint16_t mask = 0x555;
              if ((n.LFSR & 0xC) == 0xC)
                mask |= 8;
              if ((n.LFSR & 0xC00) == 0xC00)
                mask |= 0x800;
              n.LFSR &= (uint16_t)((n.LFSR >> 1) | mask);
              updateLfsr();
            }
            if (!n.narrow && old_narrow && n.stepped_in_narrow) {
              if (n.bit7_before_step)
                n.LFSR |= 0x40;
              else
                n.LFSR &= (uint16_t)~0x40;
            }
            n.LFSR |= n.narrow ? 0x4040 : 0x4000;
            n.stepped_in_narrow = n.narrow;
          }
        }
      } else if (id == HwModel::CGBD) {
        const uint8_t *map = (old & 0x80) ? kGlitchHighLow : kGlitchLowHigh;
        unsigned glitch = map[((old & 0x70) >> 1) | ((value & 0x70) >> 4)];
        if (force_glitch) {
          if (!((value ^ old) & 0x80))
            glitch = (glitch & 0x20) ? 5 : 0;
          else if (!(value & 0x80))
            glitch = (glitch & 0x10) ? 5 : 0;
          else if ((glitch & 0xF) == 1 || (glitch & 0xF) == 4)
            glitch = 5;
          else
            glitch = 0;
        } else {
          glitch &= 0xF;
        }
        const uint16_t old_lfsr = n.LFSR;
        const uint16_t mask = n.narrow ? 0x4040 : 0x4000;
        const bool conditional = (glitch == 4 || glitch == 6) &&
                                 (n.LFSR & (glitch == 4 ? 0x60 : 0x40)) != 0x40;
        if ((conditional || glitch == 2) && !(n.LFSR & 1))
          n.LFSR &= (uint16_t)~2;
        if (glitch == 1 || glitch == 2 || glitch == 4 || glitch == 6 || glitch == 8)
          stepLfsr();
        if (glitch == 1 || glitch == 2 || glitch == 4 || glitch == 5 || glitch == 6 || glitch == 8) {
          if (glitch != 8 || (old_lfsr & 3) != 2)
            n.LFSR |= mask;
          else
            n.LFSR |= old_lfsr & mask;
        } else if (glitch == 7) {
          stepLfsr();
          n.LFSR |= old_lfsr & mask;
        } else if (glitch == 3) {
          stepLfsr();
          n.LFSR &= old_lfsr;
          n.LFSR |= old_lfsr & 1;
          n.LFSR |= mask;
          updateLfsr();
        }
      }
    } else if (id == HwModel::CGBE) {
      const unsigned glitch = (value & 0x80) ? kGlitchCgbE[((old & 0x70) >> 1) | ((value & 0x70) >> 4)] : 0;
      switch (glitch) {
      case 1:
      case 6:
        stepLfsr();
        if (glitch == 6) {
          if ((n.narrow && (n.LFSR & 0x71) == 0x20) || (n.LFSR & 0x71) == 0x61)
            n.LFSR &= (uint16_t)~0x20;
          if ((n.LFSR & 0x7001) == 0x2000 || (n.LFSR & 0x7001) == 0x6001)
            n.LFSR &= (uint16_t)~0x2000;
        }
        if ((n.LFSR & 0x3) == 2)
          n.LFSR &= (uint16_t)~2;
        break;
      case 2: {
        const uint16_t prev = n.LFSR;
        stepLfsr();
        n.LFSR &= (uint16_t)(prev | 1);
        break;
      }
      case 5:
      case 3:
        if (glitch == 5) {
          if ((n.LFSR & 0x3) == 2)
            n.LFSR &= (uint16_t)(n.narrow ? ~0x4040 : ~0x4000);
          if ((n.LFSR & 0x19) == 8)
            n.LFSR &= (uint16_t)~8;
        }
        n.LFSR &= (uint16_t)~1;
        n.LFSR |= (n.LFSR >> 1) & 1;
        updateLfsr();
        n.stepped_in_narrow = n.narrow;
        break;
      case 4: {
        const uint16_t prev = n.LFSR;
        stepLfsr();
        n.LFSR &= (uint16_t)(prev | (n.narrow ? ~0x2022 : ~0x2002));
        break;
      }
      default:
        stepLfsr();
        break;
      }
    } else {
      clockLfsr();
    }
  } else if (!old_bit && new_bit) {
    if (upToCgbC()) {
      const bool previous = n.narrow;
      n.narrow = true;
      clockLfsr();
      n.narrow = previous;
      if ((value & 0xf0) <= 0x20 && glitch_bit && !(effective & 8)) {
        stepLfsr();
        n.LFSR &= (uint16_t)~(n.narrow ? 0x4040 : 0x4000);
        n.LFSR |= (uint16_t)((n.LFSR & (n.narrow ? 0x2020 : 0x2000)) << 1);
      }
    } else {
      stepLfsr();
    }
  } else if (upToCgbC()) {
    if ((value & 0xf0) <= 0x20 && !glitch_bit && !new_bit && !old_bit && (effective & 8))
      stepLfsr();
  }
  if (!cgb() && glitch_bit && !new_bit)
    n.feedback_latch = lfsrFeedback();
}

void APU::writeSquare(int index, uint8_t reg, uint8_t value) {
  SqChannel &c = core.sq[index];
  const uint8_t nrx2 = io(index == 0 ? NR12 : NR22);
  const bool ds = doubleSpeed();
  const bool was_active = core.active[index];
  if (!(value & 0x80) && core.active[index] && (io(reg) & 0x7) == 7 && (value & 7) != 7) {
    if (isCgbDE() || (c.countdown & 1)) {
      if (c.did_tick && (c.countdown >> 1) == (c.freq ^ 0x7FF)) {
        c.duty_pos = (uint8_t)((c.duty_pos - 1) & 7);
        c.suppressed = false;
      }
    }
  }

  const uint16_t old_freq = c.freq;
  c.freq = (uint16_t)((c.freq & 0xFF) | ((value & 7) << 8));
  if (c.just_reloaded)
    c.countdown = (uint16_t)((c.freq ^ 0x7FF) * 2 + 1);
  if (value & 0x80) {
    c.clock_active = (nrx2 & 0xF8) != 0;
    c.envelope.locked = false;
    c.envelope.clock = false;
    c.did_tick = false;
    bool force_unsuppressed = false;
    if (!core.active[index]) {
      if (isCgbDE() && !(value & 4) && !(((c.countdown - c.delay) / 2) & 0x400)) {
        c.duty_pos = (uint8_t)((c.duty_pos + 1) & 7);
        force_unsuppressed = true;
      }
      c.delay = (uint8_t)(6 + core.lf_div * ((gb.model().id < HwModel::CGBD && ds) ? 1 : -1));
      c.countdown = (uint16_t)((c.freq ^ 0x7FF) * 2 + c.delay);
    } else {
      unsigned extra = 0;
      if (isCgbDE()) {
        if (!c.just_reloaded && !(value & 4) && !(((c.countdown - 1 - c.delay) / 2) & 0x400)) {
          c.duty_pos = (uint8_t)((c.duty_pos + 1) & 7);
          c.suppressed = false;
        } else if (c.freq == 0x7FF && old_freq != 0x7FF && c.suppressed) {
          extra += 2;
        }
      }
      c.delay = (uint8_t)(4 - core.lf_div + extra);
      c.countdown = (uint16_t)((c.freq ^ 0x7FF) * 2 + c.delay);
    }
    c.volume = nrx2 >> 4;
    if (core.active[index])
      squareSample(index);
    c.env_countdown = nrx2 & 7;
    if ((nrx2 & 0xF8) != 0 && !core.active[index]) {
      core.active[index] = true;
      setOutput(index, 0);
      c.suppressed = !force_unsuppressed;
    }
    if (c.length == 0) {
      c.length = 0x40;
      c.length_enabled = false;
    }

    if (index == 0) {
      core.instant_sweep_done = false;
      core.sweep_shadow = 0;
      core.completed_addend = 0;
      if (io(NR10) & 7) {
        core.sweep_calc_countdown = io(NR10) & 0x7;
        core.sweep_reload_timer = ((core.lf_div ^ (ds ? 0 : 1)) && upToCgbC()) ? 3 : 2;
        core.unshifted_sweep = false;
        if (!was_active)
          core.sweep_reload_timer++;
        core.sweep_addend = (uint16_t)(core.sq[0].freq >> (io(NR10) & 7));
      } else {
        core.sweep_addend = 0;
      }
      core.restart_hold = (uint8_t)(2 - core.lf_div + ((cgb() && gb.model().id != HwModel::CGBD) ? 2 : 0));
      core.sweep_countdown = (uint8_t)(((io(NR10) >> 4) & 7) ^ 7);
    }
  }

  if (((value & 0x40) || gb.model().id == HwModel::CGB0) && !c.length_enabled &&
      (core.div_divider & 1) && c.length) {
    c.length--;
    if (c.length == 0) {
      if (value & 0x80) {
        c.length = 0x3F;
      } else {
        core.active[index] = false;
        setOutput(index, 0);
      }
    }
  }
  c.length_enabled = (value & 0x40) != 0;
}

void APU::writeWaveTrigger(uint8_t value) {
  WaveCh &w = core.wave;
  w.freq = (uint16_t)((w.freq & 0xFF) | ((value & 7) << 8));
  if (value & 0x80) {
    w.pulsed = true;
    if (!cgb() && core.active[2] && w.countdown == 0) {
      const unsigned offset = ((w.pos + 1) >> 1) & 0xF;
      uint8_t *ram = &regs[WAVE_RAM - 0x10];
      if (offset < 4 && gb.model().id != HwModel::MGB) {
        ram[0] = ram[offset];
      } else {
        const uint8_t a = ram[0];
        const uint8_t b = ram[offset & ~3u];
        const uint8_t c = ram[offset];
        ram[offset & ~3u] = (uint8_t)((a & b) | (a & c) | (b & c));
        memmove(ram, ram + (offset & ~3u), 4);
      }
    }
    w.pos = 0;
    if (core.active[2] && w.countdown == 0)
      w.sample_byte = io(WAVE_RAM);
    if (w.dac) {
      core.active[2] = true;
      setOutput(2, (uint8_t)((w.sample_byte >> 4) >> w.shift));
    }
    w.countdown = (uint16_t)((w.freq ^ 0x7FF) + 3);
    if (w.length == 0) {
      w.length = 0x100;
      w.length_enabled = false;
    }
  }

  if (((value & 0x40) || gb.model().id == HwModel::CGB0) && !w.length_enabled &&
      (core.div_divider & 1) && w.length) {
    w.length--;
    if (w.length == 0) {
      if (value & 0x80) {
        w.length = 0xFF;
      } else {
        core.active[2] = false;
        setOutput(2, 0);
      }
    }
  }
  w.length_enabled = (value & 0x40) != 0;
}

void APU::writeNoiseTrigger(uint8_t value) {
  NoiseCh &n = core.noise;
  if (value & 0x80) {
    n.envelope.locked = false;
    n.envelope.clock = false;
    if (!cgb() && (n.alignment & 3) != 0) {
      n.delayed_start = 6;
    } else {
      n.LFSR = 0;
      prepareNoiseStart();
      n.volume = io(NR42) >> 4;
      n.sample = false;
      n.env_countdown = io(NR42) & 7;
      n.did_step = (n.alignment & 3) == 2;
      if (io(NR42) & 0xF8) {
        core.active[3] = true;
        setOutput(3, 0);
      }
      if (n.length == 0) {
        n.length = 0x40;
        n.length_enabled = false;
      }
    }
  }

  if ((value & 0x40) && !n.length_enabled && (core.div_divider & 1) && n.length) {
    n.length--;
    if (n.length == 0) {
      if (value & 0x80) {
        n.length = 0x3F;
      } else {
        core.active[3] = false;
        setOutput(3, 0);
      }
    }
  }
  n.length_enabled = (value & 0x40) != 0;
}

void APU::writeReg(uint8_t reg, uint8_t value) {
  run();
  if (!core.power && reg != NR52 && reg < WAVE_RAM &&
      (cgb() || (reg != NR11 && reg != NR21 && reg != NR31 && reg != NR41)))
    return;

  if (reg >= WAVE_RAM && core.active[2]) {
    if (!cgb() && !core.wave.just_read)
      return;
    reg = (uint8_t)(WAVE_RAM + core.wave.pos / 2);
  }

  switch (reg) {
  case NR52: {
    const uint16_t lengths[4] = {core.sq[0].length, core.sq[1].length, core.wave.length, core.noise.length};
    if ((value & 0x80) && !core.power) {
      powerOn();
      core.power = true;
    } else if (!(value & 0x80) && core.power) {
      for (int i = 0; i < 4; i++)
        setOutput(i, 0);
      core = Core{};
      memset(regs, 0, WAVE_RAM - 0x10);
    }
    if (!cgb()) {
      core.sq[0].length = lengths[0];
      core.sq[1].length = lengths[1];
      core.wave.length = lengths[2];
      core.noise.length = lengths[3];
    }
    break;
  }

  case NR10: {
    if (core.sweep_calc_countdown || core.sweep_reload_timer)
      sweepWriteGlitch(value);
    bool old_negate = (io(NR10) & 8) != 0;
    io(NR10) = value;
    if (upToCgbC())
      old_negate = true;
    if (core.sweep_shadow + core.completed_addend + (old_negate ? 1 : 0) > 0x7FF && !(value & 8)) {
      core.active[0] = false;
      setOutput(0, 0);
    }
    triggerSweep();
    break;
  }

  case NR11:
  case NR21: {
    core.sq[reg == NR21].length = (uint16_t)(0x40 - (value & 0x3F));
    if (!core.power)
      value &= 0x3F;
    break;
  }

  case NR12:
  case NR22: {
    const int index = reg == NR22;
    SqChannel &c = core.sq[index];
    if ((value & 0xF8) == 0) {
      io(reg) = value;
      core.active[index] = false;
      c.clock_active = false;
      setOutput(index, 0);
    } else if (core.active[index]) {
      nrx2Glitch(c.volume, value, io(reg), c.env_countdown, c.envelope);
      squareSample(index);
    }
    break;
  }

  case NR13:
  case NR23: {
    SqChannel &c = core.sq[reg == NR23];
    c.freq = (uint16_t)((c.freq & ~0xFF) | value);
    if (c.just_reloaded)
      c.countdown = (uint16_t)((c.freq ^ 0x7FF) * 2 + 1);
    break;
  }

  case NR14:
  case NR24:
    writeSquare(reg == NR24, reg, value);
    break;

  case NR30: {
    WaveCh &w = core.wave;
    w.dac = (value & 0x80) != 0;
    if (!w.dac) {
      w.pulsed = false;
      if (core.active[2]) {
        if (w.countdown == 0)
          w.sample_byte = io((uint8_t)(WAVE_RAM + (gb.cpu.regs().PC & 0xF)));
        else if (w.just_read && upToCgbC())
          w.sample_byte = io((uint8_t)(WAVE_RAM + (NR30 & 0xF)));
      }
      core.active[2] = false;
      setOutput(2, 0);
    }
    break;
  }
  case NR31:
    core.wave.length = (uint16_t)(0x100 - value);
    break;
  case NR32:
    core.wave.shift = kWaveShift[(value >> 5) & 3];
    if (core.active[2])
      waveSample();
    break;
  case NR33:
    core.wave.freq = (uint16_t)((core.wave.freq & ~0xFF) | value);
    if (core.wave.bugged_read == 1)
      core.wave.countdown = core.wave.freq ^ 0x7FF;
    break;
  case NR34:
    writeWaveTrigger(value);
    break;

  case NR41:
    core.noise.length = (uint16_t)(0x40 - (value & 0x3F));
    break;

  case NR42: {
    NoiseCh &n = core.noise;
    if ((value & 0xF8) == 0) {
      if (core.active[3] && (io(NR43) & 7)) {
        if (n.countdown <= 2)
          n.counter++;
        n.background_counting = false;
      }
      if (!cgb())
        n.background_counting = false;
      io(reg) = value;
      core.active[3] = false;
      setOutput(3, 0);
      n.counting = false;
    } else if (core.active[3]) {
      nrx2Glitch(n.volume, value, io(reg), n.env_countdown, n.envelope);
      setOutput(3, n.sample ? n.volume : 0);
    }
    break;
  }

  case NR43: {
    NoiseCh &n = core.noise;
    if (n.reloaded) {
      unsigned divisor = (value & 0x07) << 2;
      if (!divisor)
        divisor = 2;
      static const uint8_t late[4] = {2, 1, 0, 3};
      static const uint8_t early[4] = {2, 1, 4, 3};
      const uint8_t *extra = upToCgbC() ? early : late;
      n.countdown = (uint8_t)(divisor + (divisor == 2 ? 0 : extra[n.alignment & 3]));
    }
    if (upToCgbC()) {
      if (n.reloaded) {
        const bool old_bit = (n.counter >> (io(NR43) >> 4)) & 1;
        const bool glitch_bit = (n.counter >> 7) & 1;
        const bool new_bit = (n.counter >> (value >> 4)) & 1;
        if (!old_bit && new_bit && glitch_bit) {
          const uint16_t previous = (uint16_t)((n.counter - 1) & 0x3FFF);
          const bool was = (previous >> (io(NR43) >> 4)) & 1;
          const bool mid = (previous >> 7) & 1;
          const bool now = (previous >> (value >> 4)) & 1;
          if (was && !now && mid)
            stepLfsr();
        }
      }
      writeNR43(0xFF);
    }
    writeNR43(value);
    break;
  }

  case NR44:
    writeNoiseTrigger(value);
    break;

  default:
    break;
  }
  io(reg) = value;
  recompute_mix();
}

void APU::recompute_mix(){
  if (!core.power) {
    mix_lft = 0.f;
    mix_rght = 0.f;
    return;
  }
  const uint8_t pan = io(NR51);//reads the stereo router register
  const uint8_t vol = io(NR50);//read volume FF24 == NR50
  /*
    bits 4-6 -> left volume
    bits 0-2 -> right volume
   */
  float lft = 0.f, rght = 0.f;
  for(int i = 0; i < 4; i++){//loops through the channel
    const float analog = dacEnabled(i) ? (core.out[i] / 7.5f - 1.f) : 0.f;
    if(pan & (0x10 << i)) lft += analog;
    if(pan & (0x01 << i)) rght += analog;
  }
  mix_lft = lft * (float)(((vol >> 4) & 7) + 1)/8.f/4.f;//apply master volume
  mix_rght = rght * (float)((vol & 7) + 1)/8.f/4.f;//master volume
}

void APU::tick(uint8_t cycles) {
  run();
  recompute_mix();
  sum_lft += mix_lft * (float)cycles;
  sum_rght += mix_rght * (float)cycles;
  sample_cycles += cycles;
  sample_acc += cycles * cur_rate;
  if (sample_acc >= kCPUClock) {
    sample_acc -= kCPUClock;
    emit_sample();
  }
}

void APU::init(bool cgbHardware) {
  memset(regs, 0, sizeof(regs));//initialize sound registers
  powerOn();
  core.power = true;
  memcpy(regs, kPowerUpRegs, sizeof(kPowerUpRegs));//copies data from one memory location to another
  io(NR52) = 0x80;
  if (cgbHardware)
    for (int i = 0; i < 16; i++)
      io((uint8_t)(WAVE_RAM + i)) = (i & 1) ? 0xFF : 0x00;
  SqChannel &first = core.sq[0];
  first.freq = 0x7C1;
  first.duty_pos = cgbHardware ? 6 : 2;
  first.duty_output = kDuty[2][first.duty_pos] != 0;
  first.countdown = cgbHardware ? 73 : 11;
  first.length = 0x40;
  first.env_countdown = 3;
  first.envelope.locked = true;
  first.clock_active = true;
  core.active[0] = (gb.model().NR52 & 0x01) != 0;
  charge_factor = (float)std::pow(cgbHardware ? 0.998943 : 0.999958,
                                  (double)kCPUClock / (double)kSampleRate);
  //reset audio timing
  sample_acc = 0;
  sample_cycles = 0;
  sum_lft = 0.f;
  sum_rght = 0.f;
  out_count = 0;
  cur_rate = base_rate();
  aud_playing = false;
  avg_queued = (float)(kSampleRate / 20 * 2 * sizeof(float));
  underruns = 0;
  drop = 0;
  recompute_mix();
  cap_lft = mix_lft;
  cap_rght = mix_rght;
  if (headless) {
    stream = nullptr;
    return;
  }
  if (!open_stream())
    return;
#if APU_DEBUG
  fprintf(stderr, "[APU] init: cgb=%d stream=%s\n", (int)cgbHardware, stream ? "OK" : "NULL");
#endif
#if APU_FORCE_TONE
  write(0xFF26, 0x80);//power on
  write(0xFF24, 0x77);//max vol on both sides
  write(0xFF25, 0xFF);//all channels to both sides
  write(0xFF11, 0x80);//50% duty
  write(0xFF12, 0xF0);//volume 15, DAC on
  write(0xFF13, 0x00);//frequency low
  write(0xFF14, 0x87);//trigger, freq high
#endif
  Log_INFO("audio stream opened: 48000 Hz stereo float");
}

uint8_t APU::read(uint16_t address) {
  if (cgb() && (address == 0xFF76 || address == 0xFF77)) {
    run();
    const int low = address == 0xFF76 ? 0 : 2;
    uint8_t value = (uint8_t)((core.active[low] ? core.out[low] : 0) |
                              (core.active[low + 1] ? core.out[low + 1] << 4 : 0));
    if (upToCgbC())
      value &= core.pcm_mask[low / 2];
    return value;
  }
  if (address < 0xFF10 || address > 0xFF3F)
    return 0xFF;
  return readReg((uint8_t)address);
}

void APU::write(uint16_t add, uint8_t value) {
#if APU_DEBUG
  dbg_writes++;
  if (dbg_writes <= 20) {
    fprintf(stderr, "[APU] write %04X = %02X\n", (unsigned)add, (unsigned)value);
  }
#endif
  if (add < 0xFF10 || add > 0xFF3F)
    return;
  writeReg((uint8_t)add, value);
}

void APU::state(StateStream &s) {
  s.io(core.power);
  s.io(core.pending);
  s.io(core.out);
  s.io(core.active);
  s.io(core.div_divider);
  s.io(core.lf_div);
  s.io(core.sweep_countdown);
  s.io(core.sweep_calc_countdown);
  s.io(core.sweep_reload_timer);
  s.io(core.sweep_addend);
  s.io(core.sweep_shadow);
  s.io(core.unshifted_sweep);
  s.io(core.instant_sweep_done);
  s.io(core.restart_hold);
  s.io(core.completed_addend);
  auto envelope = [&s](EnvelopeClock &e) {
    s.io(e.locked);
    s.io(e.clock);
    s.io(e.should_lock);
  };
  for (SqChannel &c : core.sq) {
    s.io(c.length);
    s.io(c.volume);
    s.io(c.env_countdown);
    s.io(c.duty_pos, 0, 7);
    s.io(c.suppressed);
    s.io(c.countdown);
    s.io(c.freq);
    s.io(c.length_enabled);
    envelope(c.envelope);
    s.io(c.delay);
    s.io(c.did_tick);
    s.io(c.just_reloaded);
    s.io(c.clock_active);
    s.io(c.duty_output);
  }
  WaveCh &w = core.wave;
  s.io(w.dac);
  s.io(w.length);
  s.io(w.shift, 0, 4);
  s.io(w.freq);
  s.io(w.length_enabled);
  s.io(w.countdown);
  s.io(w.pos, 0, 31);
  s.io(w.sample_byte);
  s.io(w.just_read);
  s.io(w.pulsed);
  s.io(w.bugged_read);
  NoiseCh &n = core.noise;
  s.io(n.length);
  s.io(n.volume);
  s.io(n.env_countdown);
  s.io(n.LFSR);
  s.io(n.narrow);
  s.io(n.countdown);
  s.io(n.counter);
  s.io(n.length_enabled);
  s.io(n.alignment);
  s.io(n.sample);
  s.io(n.did_step);
  s.io(n.reloaded);
  s.io(n.delayed_start);
  envelope(n.envelope);
  s.io(n.counting);
  s.io(n.background_counting);
  s.io(n.stepped_in_narrow);
  s.io(n.bit7_before_step);
  s.io(n.started_without_dac);
  s.io(n.feedback_latch);
  s.io(core.skip_div_event, 0, 2);
  s.io(core.pcm_mask);
  s.io(core.pending_envelope_tick);
  s.io(regs);
  s.io(mix_lft);
  s.io(mix_rght);
  s.io(sample_acc, 0, kCPUClock - 1);
  s.io(sample_cycles);
  s.io(sum_lft);
  s.io(sum_rght);
  s.io(cap_lft);
  s.io(cap_rght);
}
