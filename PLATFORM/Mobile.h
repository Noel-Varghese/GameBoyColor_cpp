#pragma once
#include <SDL3/SDL_rect.h>
#include <cstdint>
#include <string>
#include <vector>

struct SDL_Window;
union SDL_Event;

namespace mobile {

enum class Action { None, Menu, Fast, Save, Load, Swap };

enum class Icon {
  Games, Save, Sparkle, Gear, Play, Load, Speed, Screen, Cheat, Link, Wifi, Next, Unlink, CloseGame,
  Import, Export, File, Library, Quit, Back, Count
};

SDL_FRect safe_area(SDL_Window *win);
SDL_FRect screen_area(SDL_Window *win);
uint8_t buttons_down(SDL_Window *win);
void finger_event(SDL_Window *win, const SDL_Event &e);
Action take_action(SDL_Window *win);
void release_all();
void set_swap(int player);
void draw_buttons(SDL_Window *win, uint8_t down, bool fast);
void preview(float width);
bool link_card(bool split, const char *label, float width, bool selected);
bool tile(Icon icon, const char *label, float width, float height, bool active = false, bool enabled = true);
void begin_sheet(SDL_Window *win, bool opened);
void end_sheet();
void drag_scroll();
bool scrolled(double pressed_at);
void open_editor();
void close_editor();
bool editing();
void reset_layout();
void draw_editor(SDL_Window *win);
void free_art();

}

namespace platform {

void pick_file(int what, const std::string &folder, const std::string &kinds, bool many);
void pick_folder(int what, const std::string &folder, const std::string &kinds);
void create_file(int what, const std::string &folder, const std::string &name);
bool take_picked(int &what, std::string &path);
void file_written(const std::string &path);
bool load_image(const std::string &name, int &w, int &h, std::vector<uint32_t> &argb);

}
