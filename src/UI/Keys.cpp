#include "Keys.h"
#include "../JOYPAD/JOYPAD.h"
#include <SDL3/SDL_scancode.h>

const char *const kButtonNames[KeyMap::kButtons] = {"Up", "Down", "Left", "Right", "A", "B", "Select", "Start"};

static constexpr uint8_t kButtonBits[KeyMap::kButtons] = {JOY_UP, JOY_DOWN, JOY_LEFT,   JOY_RIGHT,
                                                          JOY_A,  JOY_B,    JOY_SELECT, JOY_START};

KeyMap Keys_default() {
  return {{{SDL_SCANCODE_W, 0},
           {SDL_SCANCODE_S, 0},
           {SDL_SCANCODE_A, 0},
           {SDL_SCANCODE_D, 0},
           {SDL_SCANCODE_K, 0},
           {SDL_SCANCODE_L, 0},
           {SDL_SCANCODE_RSHIFT, SDL_SCANCODE_BACKSPACE},
           {SDL_SCANCODE_RETURN, 0}}};
}

bool Keys_allowed(int scancode) {
  return scancode > 0 && scancode < SDL_SCANCODE_COUNT && scancode != SDL_SCANCODE_ESCAPE &&
         scancode != SDL_SCANCODE_TAB && scancode != SDL_SCANCODE_F11 && scancode != SDL_SCANCODE_DELETE;
}

void Keys_bind(KeyMap &map, int button, int slot, int scancode) {
  if (!Keys_allowed(scancode))
    return;
  const int before = map.key[button][slot];
  for (auto &row : map.key)
    for (int &key : row)
      if (key == scancode)
        key = before;
  map.key[button][slot] = scancode;
}

uint8_t Keys_pressed(const bool *down, const KeyMap &map) {
  uint8_t pressed = 0;
  for (int i = 0; i < KeyMap::kButtons; i++)
    for (int key : map.key[i])
      if (key > 0 && key < SDL_SCANCODE_COUNT && down[key])
        pressed |= kButtonBits[i];
  return pressed;
}
