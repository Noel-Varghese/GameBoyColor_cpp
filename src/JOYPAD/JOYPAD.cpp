#include "JOYPAD.h"
#include "../CORE/GameBoyColor.h"
#include "../Memory/MemoryBus.h"
#include "../Cartridge/Cartridge.h"
#include "../MODEL/Model.h"
#include "../STATE/StateStream.h"


uint8_t Joypad::ip_lines() {
  if (players > 1 && select_bits == 0x30)
    return (uint8_t)(0x0F - player);
  uint8_t lines = 0x0F;
  if (player != 0)
    return lines;
  if (!(select_bits & 0x10))
    lines &= (uint8_t)~(pressed & 0x0F);
  if (!(select_bits & 0x20))
    lines &= (uint8_t)~((pressed >> 4) & 0x0F);
  return lines;
}

void Joypad::init() {
  pressed = 0;
  select_bits = gb.model().JoypadSelect;
  sgb_listening = gb.model().SuperGameBoy && gb.cart.read(0x146) == 0x03 && gb.cart.read(0x14B) == 0x33;
  sgb_ready = sgb_stop = false;
  sgb_header = sgb_bits = 0;
  players = 1;
  player = 0;
}

void Joypad::sgb_receive(uint8_t before, uint8_t now) {
  if ((now & 0x20) && !(before & 0x20) && !(players & 1))
    player = (uint8_t)((player + 1) & (players - 1));
  if (now == 0x00) {
    sgb_ready = false;
    if ((sgb_bits & 127) != 0 || sgb_bits == 0 || sgb_stop) {
      sgb_bits = sgb_header = 0;
      sgb_stop = false;
    }
    return;
  }
  if (now != 0x30)
    return;
  if (before == 0x00) {
    sgb_ready = true;
    return;
  }
  if (before == 0x30 || !sgb_ready)
    return;
  if (sgb_stop) {
    const int packets = (sgb_header & 0xF1) == 0xF1 || (sgb_header & 7) == 0 ? 1 : sgb_header & 7;
    if (sgb_bits == packets * 128) {
      if ((sgb_header & 0xFF) >> 3 == 0x11) {
        players = (uint8_t)(((sgb_header >> 8) & 3) + 1);
        if (players == 3)
          player++;
        player &= (uint8_t)(players - 1);
      }
      sgb_bits = sgb_header = 0;
    }
    sgb_ready = sgb_stop = false;
  } else if (sgb_bits < 7 * 128) {
    if (before == 0x10 && sgb_bits < 16)
      sgb_header |= (uint16_t)(1u << sgb_bits);
    sgb_bits++;
    if ((sgb_bits & 127) == 0)
      sgb_stop = true;
  }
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
  if (sgb_listening)
    sgb_receive(select_bits, val & 0x30);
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
  s.io(sgb_ready);
  s.io(sgb_stop);
  s.io(sgb_header);
  s.io(sgb_bits, 0, 7 * 128);
  s.io(players, 1, 4);
  s.io(player, 0, 3);
}
