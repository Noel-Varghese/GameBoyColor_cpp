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

void Joypad_init();
void Joypad_set(uint8_t pressed_mask);
uint8_t Joypad_read();
void Joypad_write(uint8_t val);
bool is_any_pressed();
bool JoypadConsumeWake();

void Joypad_state(StateStream &s);
