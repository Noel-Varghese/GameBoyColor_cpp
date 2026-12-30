#include "timer.h"
#include "../CORE/GameBoyColor.h"
#include "../Memory/MemoryBus.h"
#include "../APU/APU.h"
#include "../CPU/CPU.h"
#include "../MODEL/Model.h"
#include "../STATE/StateStream.h"
#include <cstdint>

/*
  Clock select	Increment every	Frequency (Hz)
DMG,        SGB2,        CGB in
                       normal-speed
                        mode	 SGB1	 CGB in
                                        double-speed
                                         mode
00	256 M-cycles	4096	~4194	8192
01	4 M-cycles	262144	~268400	524288
10	16 M-cycles	65536	~67110	131072
11	64 M-cycles	16384	~16780	32768
 */
static const uint16_t kTacWriteBias = 0;
static const uint16_t kSerialPhase = 0;

static const uint16_t kWatchedBit[4] = {0x0200, 0x0008, 0x0020, 0x0080};
static bool TimerSignal(uint16_t counter, uint8_t control) {
  return (control & 0x04) && (counter & kWatchedBit[control & 0x03]);
}

void Timer::increment_TIMA() {
  TIMA++;
  if (TIMA == 0)
    reload_CountDown = 4;
}

void Timer::init() {
  div_counter = gb.model().div_Counter;
  gb.bus.set_serial_clock((div_counter & 0x100) != 0);
  TIMA = 0;
  TMA = 0;
  TAC = 0;
  reload_CountDown = 0;
  reloadedThisTick = false;
  divHold = 0;
  divSilent = 0;
  apuPhase = 0;
  writingDiv = false;
}

void Timer::hold_div(uint8_t audible, uint8_t silent) {
  divHold = (uint8_t)(audible + silent);
  divSilent = silent;
}

void Timer::set_sgb_boot_div(int headerOnes) {
  div_counter = (uint16_t)(0xDD74 - 4 * headerOnes);
  gb.bus.set_serial_clock((div_counter & 0x100) != 0);
}

uint16_t Timer::apu_div_bit(){return gb.bus.double_speed() ? 0x2000: 0x1000;}

void Timer::clock_apu() {
  if (gb.apu.envelope_tick_pending())
    gb.apu.delayed_envelope_tick();
  gb.apu.clock(gb.bus.double_speed() ? 1 : 2);
}

void Timer::tick(uint8_t cycles) {
  reloadedThisTick = false;
  const uint16_t apu_bit = apu_div_bit();
  const uint16_t ser_bit = gb.bus.serial_clock_bit();
  for (uint8_t i = 0; i < cycles; i++) {
    if (reload_CountDown && --reload_CountDown == 0) {
      TIMA = TMA;
      gb.bus.request_interrupt(2);
      reloadedThisTick = true;
    }
    if (divHold) {
      divHold--;
      if (divHold >= divSilent && (++apuPhase & 3) == 0)
        clock_apu();
      continue;
    }
    if (gb.cpu.is_stopped()) {
      if ((++apuPhase & 3) == 0)
        clock_apu();
      continue;
    }
    uint16_t oldCounter = div_counter;
    bool before = TimerSignal(div_counter, TAC);
    div_counter++;
    bool after = TimerSignal(div_counter, TAC);
    if (before && !after)
      increment_TIMA();
    if ((oldCounter & apu_bit) && !(div_counter & apu_bit))
      gb.apu.div_event();
    else if (!(oldCounter & apu_bit) && (div_counter & apu_bit))
      gb.apu.div_secondary_event();
    if (ser_bit && (uint16_t)(oldCounter + kSerialPhase) & ser_bit &&
        !((uint16_t)(div_counter + kSerialPhase) & ser_bit))
      gb.bus.serial_edge();
    if ((div_counter & 3) == 0)
      clock_apu();
  }
}

uint8_t Timer::read(uint16_t add) {
  switch (add) {
  case 0xFF04:
    return (uint8_t)(div_counter >> 8);
  case 0xFF05:
    return TIMA;
  case 0xFF06:
    return TMA;
  default:
    return (uint8_t)(0xF8 | (TAC & 0x07));
  }
}

void Timer::write(uint16_t add, uint8_t val) {
  switch (add) {
  case 0xFF04:
    if (TimerSignal(div_counter, TAC))
      increment_TIMA();
    if (div_counter & apu_div_bit()) {
      writingDiv = true;
      gb.apu.div_event();
      writingDiv = false;
    }
    {
      const uint16_t sb = gb.bus.serial_clock_bit();
      if (sb && ((uint16_t)(div_counter + kSerialPhase) & sb))
        gb.bus.serial_edge();
    }
    div_counter = 0;
    break;
  case 0xFF05:
    if (reloadedThisTick)
      break;
    reload_CountDown = 0;
    TIMA = val;
    break;
  case 0xFF06:
    TMA = val;
    if (reloadedThisTick)
      TIMA = val;
    break;
  default:{
    uint8_t newTAC = val & 0x07;
    const uint16_t dc = (uint16_t)(div_counter + kTacWriteBias);
    bool b4 = TimerSignal(dc, TAC);
    bool After = TimerSignal(dc, newTAC);
    TAC = newTAC;
    if (b4 && !After)
      increment_TIMA();
    break;
  }
  }
}

void Timer::state(StateStream &s) {
  s.io(div_counter);
  s.io(TIMA);
  s.io(TMA);
  s.io(TAC);
  s.io(reload_CountDown, 0, 4);
  s.io(reloadedThisTick);
  s.io(divHold, 0, 8);
  s.io(divSilent, 0, 8);
  s.io(apuPhase);
}
