#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "StateMenu.h"

struct SDL_Window;
class NetLink;
struct GameBoyColor;

constexpr int UI_LINK_PAD = 6;

struct GameUIScreen {
  const uint32_t *pixels;
  std::string label;
};
struct GameUIScreens {
  std::vector<GameUIScreen> list;
  int active = 0;
  int max = 4;
  NetLink *net = nullptr;
};

struct GameUIResult {
  bool quit = false;
  bool library = false;
  bool settings = false;
  bool typing = false;
  std::string load;
  int speed = 0;             
  StateRequest state;
  bool link_add = false;
  bool link_next = false;
  bool link_close = false;
  bool link_drop = false;
  int link_select = -1;
  uint8_t touch = 0;
};

GameUIResult GameUI_frame(SDL_Window* win, const uint32_t* pixels, GameBoyColor& gb,
                          const std::string& rom, int speedPercent,
                          const GameUIScreens &screens);

bool GameUI_paused();        
void GameUI_stateResult(const StateRequest& request, bool ok, const std::string& message);
void GameUI_reset();        
void GameUI_shutdown();
void GameUI_message(const std::string &text, bool error = false);
