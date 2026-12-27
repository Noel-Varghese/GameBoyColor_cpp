#pragma once
#include <cstdint>
#include <string>
struct SDL_Window;
struct SDL_Renderer;
struct SDL_Texture;
class Cartridge;
class CheatManager;

constexpr int UI_MENU_H = 24;

struct GameUIResult {
  bool quit = false;
  bool library = false;
  bool typing = false;
  std::string load;
};

GameUIResult GameUI_frame(SDL_Window* win, SDL_Renderer* ren, SDL_Texture* tex,
                          const uint32_t* pixels, Cartridge& cart, CheatManager& cheats, const std::string& rom);
