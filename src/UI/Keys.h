#pragma once
#include <cstdint>

struct KeyMap {
  static constexpr int kButtons = 8;
  static constexpr int kSlots = 2;
  int key[kButtons][kSlots];
};

extern const char *const kButtonNames[KeyMap::kButtons];

KeyMap Keys_default();
bool Keys_allowed(int scancode);
void Keys_bind(KeyMap &map, int button, int slot, int scancode);
uint8_t Keys_pressed(const bool *down, const KeyMap &map);
