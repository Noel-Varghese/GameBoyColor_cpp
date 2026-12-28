#include "timer.h"
#include "../Memory/MemoryBus.h"
#include "../APU/APU.h"
#include "../MODEL/Model.h"
#include "../STATE/StateStream.h"
#include <cstdint>

static uint16_t div_counter = 0;
static uint8_t TIMA = 0; // FF05: timer counter
static uint8_t TMA = 0;  // FF06: timer modulo
static uint8_t TAC = 0;  // FF07: timer control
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
static const uint16_t kTacWriteBias = 8;
static const uint16_t kSerialPhase = 4;
static uint8_t reload_CountDown = 0;
static bool reloadedThisTick = false;

static const uint16_t kWatchedBit[4] = {0x0200, 0x0008, 0x0020, 0x0080};
static bool TimerSignal(uint16_t counter, uint8_t control) {
  return (control & 0x04) && (counter & kWatchedBit[control & 0x03]);
}

static void incrementTIMA() {
  TIMA++;
  if (TIMA == 0)
    reload_CountDown = 4;
}

void Timer_init() {
  div_counter = ModelGet().div_Counter;
  TIMA = 0;
  TMA = 0;
  TAC = 0;
  reload_CountDown = 0;
  reloadedThisTick = false;
}

static inline uint16_t apu_div_bit(){return MemoryBus_DoubleSpeed() ? 0x2000: 0x1000;}

void TimerTick(uint8_t cycles) {
  reloadedThisTick = false;
  const uint16_t apu_bit = apu_div_bit();
  const uint16_t ser_bit = MemoryBus_SerialClockBit();
  for (uint8_t i = 0; i < cycles; i++) {
    if (reload_CountDown && --reload_CountDown == 0) {
      TIMA = TMA;
      MemoryBusRequestInterrupt(2);
      reloadedThisTick = true;
    }
    uint16_t oldCounter = div_counter;
    bool before = TimerSignal(div_counter, TAC);
    div_counter++;
    bool after = TimerSignal(div_counter, TAC);
    if (before && !after)
      incrementTIMA();
    if ((oldCounter & apu_bit) && !(div_counter & apu_bit))
      APU_div_event();
    if (ser_bit && (uint16_t)(oldCounter + kSerialPhase) & ser_bit &&
        !((uint16_t)(div_counter + kSerialPhase) & ser_bit))
      MemoryBus_SerialEdge();
  }
}

uint8_t Timer_read(uint16_t add) {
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

void Timer_write(uint16_t add, uint8_t val) {
  switch (add) {
  case 0xFF04:
    if (TimerSignal(div_counter, TAC))
      incrementTIMA();
    if (div_counter & apu_div_bit())
      APU_div_event();
    {
      const uint16_t sb = MemoryBus_SerialClockBit();
      if (sb && ((uint16_t)(div_counter + kSerialPhase) & sb))
        MemoryBus_SerialEdge();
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
      incrementTIMA();
    break;
  }
  }
}

void Timer_state(StateStream &s) {
  s.io(div_counter);
  s.io(TIMA);
  s.io(TMA);
  s.io(TAC);
  s.io(reload_CountDown, 0, 4);
  s.io(reloadedThisTick);
}
