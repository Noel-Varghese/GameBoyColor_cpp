#pragma once
#include <cstdint>
#include <string>
#include "StateMenu.h"

struct SDL_Window;
class Cartridge;
class CheatManager;

constexpr int UI_MENU_H = 24;

struct GameUIResult {
  bool quit = false;
  bool library = false;
  bool typing = false;
  std::string load;
  int speed = 0;             
  StateRequest state;
};

GameUIResult GameUI_frame(SDL_Window* win, const uint32_t* pixels, Cartridge& cart,
                          CheatManager& cheats, const std::string& rom,
                          int speedPercent);

bool GameUI_paused();        
void GameUI_stateResult(const StateRequest& request, bool ok, const std::string& message);
void GameUI_reset();        
void GameUI_shutdown();
