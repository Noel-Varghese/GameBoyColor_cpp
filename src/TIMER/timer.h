#pragma once
#include <cstdint>

class StateStream;
struct GameBoyColor;

class Timer {
public:
  explicit Timer(GameBoyColor &gb) : gb(gb) {}

  void init(); // to initialize timer state
  void set_sgb_boot_div(int headerOnes);
  void hold_div(uint8_t audible, uint8_t silent);
  void tick(uint8_t cycles);              // CPU cycles
  uint8_t read(uint16_t address);         // return timer registers value
  void write(uint16_t address, uint8_t val); // handle CPU writes
  void state(StateStream &s);
  uint16_t div() const { return div_counter; }
  bool writing_div() const { return writingDiv; }

private:
  void increment_TIMA();
  uint16_t apu_div_bit();
  GameBoyColor &gb;
  uint16_t div_counter = 0;
  uint8_t TIMA = 0; // FF05: timer counter
  uint8_t TMA = 0;  // FF06: timer modulo
  uint8_t TAC = 0;  // FF07: timer control
  uint8_t reload_CountDown = 0;
  bool reloadedThisTick = false;
  uint8_t divHold = 0;
  uint8_t divSilent = 0;
  uint8_t apuPhase = 0;
  bool writingDiv = false;
  void clock_apu();
};
