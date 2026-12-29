#pragma once
#include <string>

struct GameBoyColor;

// The "Save state / Load state" window: a grid of slots with previews.
// It only asks for actions; the main loop owns the machine and performs them.

struct StateRequest {
  enum Kind { None, Save, Load, Erase };
  Kind kind = None;
  int slot = 0;
};

enum class StateMenuMode { Save, Load };

void StateMenu_open(StateMenuMode mode);
void StateMenu_close();
bool StateMenu_isOpen();
void StateMenu_refresh(); // slot files changed, read them again
StateRequest StateMenu_draw(GameBoyColor &gb, const std::string &rom);
void StateMenu_shutdown(); // frees the preview textures
