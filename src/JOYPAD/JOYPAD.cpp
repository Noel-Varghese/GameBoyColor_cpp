#include "JOYPAD.h"
#include "../Memory/MemoryBus.h"
#include "../MODEL/Model.h"
#include "../STATE/StateStream.h"

static uint8_t pressed = 0;
static uint8_t select_bits = 0x30;
static bool wake_req = false;

static uint8_t ip_lines() {
  uint8_t lines = 0x0F;
  if (!(select_bits & 0x10))
    lines &= (uint8_t)~(pressed & 0x0F);
  if (!(select_bits & 0x20))
    lines &= (uint8_t)~((pressed >> 4) & 0x0F);
  return lines;
}

void Joypad_init() {
  pressed = 0;
  select_bits = ModelGet().JoypadSelect;
}

void Joypad_set(uint8_t pressed_mask) {
  uint8_t b4 = ip_lines();
  if (pressed_mask & (uint8_t)~pressed)
    wake_req = true;
  pressed = pressed_mask;
  uint8_t after = ip_lines();
  if (b4 & (uint8_t)~after)
    MemoryBusRequestInterrupt(4);
}

uint8_t Joypad_read() {
  return(uint8_t)(0xC0 | (select_bits & 0x30) | ip_lines());
}

void Joypad_write(uint8_t val) {
  uint8_t b4 = ip_lines();
  select_bits = val & 0x30;
  uint8_t after = ip_lines();
  if (b4 & (uint8_t)~after)
    MemoryBusRequestInterrupt(4);
}

bool is_any_pressed() {
  return pressed != 0;
}

bool JoypadConsumeWake() {
  bool res = wake_req;
  wake_req = false;
  return res;
}

void Joypad_state(StateStream &s) {
  s.io(pressed);
  s.io(select_bits);
  s.io(wake_req);
}
