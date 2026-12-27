#pragma once
#include <cstdint>
#include <string>
struct SDL_Window;
class Cartridge;

constexpr int UI_MENU_H = 24;

struct GameUIResult {
  bool quit = false;
  bool library = false;
  bool typing = false;
  std::string load;
};

GameUIResult GameUI_frame(SDL_Window* win, const uint32_t* pixels, Cartridge& cart, const std::string& rom);
