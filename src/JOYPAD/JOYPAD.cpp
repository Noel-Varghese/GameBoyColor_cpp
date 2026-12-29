#include "JOYPAD.h"
#include "../CORE/GameBoyColor.h"
#include "../Memory/MemoryBus.h"
#include "../MODEL/Model.h"
#include "../STATE/StateStream.h"


uint8_t Joypad::ip_lines() {
  uint8_t lines = 0x0F;
  if (!(select_bits & 0x10))
    lines &= (uint8_t)~(pressed & 0x0F);
  if (!(select_bits & 0x20))
    lines &= (uint8_t)~((pressed >> 4) & 0x0F);
  return lines;
}

void Joypad::init() {
  pressed = 0;
  select_bits = gb.model().JoypadSelect;
}

void Joypad::set(uint8_t pressed_mask) {
  uint8_t b4 = ip_lines();
  if (pressed_mask & (uint8_t)~pressed)
    wake_req = true;
  pressed = pressed_mask;
  uint8_t after = ip_lines();
  if (b4 & (uint8_t)~after)
    gb.bus.request_interrupt(4);
}

uint8_t Joypad::read() {
  return(uint8_t)(0xC0 | (select_bits & 0x30) | ip_lines());
}

void Joypad::write(uint8_t val) {
  uint8_t b4 = ip_lines();
  select_bits = val & 0x30;
  uint8_t after = ip_lines();
  if (b4 & (uint8_t)~after)
    gb.bus.request_interrupt(4);
}

bool Joypad::any_pressed() {
  return pressed != 0;
}

bool Joypad::consume_wake() {
  bool res = wake_req;
  wake_req = false;
  return res;
}

void Joypad::state(StateStream &s) {
  s.io(pressed);
  s.io(select_bits);
  s.io(wake_req);
}
