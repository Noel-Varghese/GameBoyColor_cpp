#pragma once
#include <cstdint>

class StateStream;

enum JoypadButton : uint8_t {
  JOY_RIGHT = 0x01,
  JOY_LEFT = 0x02,
  JOY_UP = 0x04,
  JOY_DOWN = 0x08,
  JOY_A = 0x10,
  JOY_B = 0x20,
  JOY_SELECT = 0x40,
  JOY_START = 0x80
};

struct GameBoyColor;

class Joypad {
public:
  explicit Joypad(GameBoyColor &gb) : gb(gb) {}

  void init();
  void set(uint8_t pressed_mask);
  uint8_t read();
  void write(uint8_t val);
  bool any_pressed();
  bool consume_wake();
  void state(StateStream &s);

private:
  uint8_t ip_lines();
  void sgb_receive(uint8_t before, uint8_t now);
  GameBoyColor &gb;
  uint8_t pressed = 0;
  uint8_t select_bits = 0x30;
  bool wake_req = false;
  bool sgb_listening = false;
  bool sgb_ready = false;
  bool sgb_stop = false;
  uint16_t sgb_header = 0;
  uint16_t sgb_bits = 0;
  uint8_t players = 1;
  uint8_t player = 0;
};
