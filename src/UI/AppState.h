#pragma once
#include "Keys.h"
#include <string>
struct SDL_Window;

constexpr int UI_FONT_MIN = 12, UI_FONT_MAX = 28;

#ifdef LEARNBOY_MOBILE
constexpr int UI_THEMES = 2, UI_CONTROLS = 10;
struct UIControl {
  float x = -1.0f, y = -1.0f, size = 1.0f;
};
#endif

struct UISetting {
  float accent[3] = {1.0f, 0.82f, 0.15f};
  float bright = 1.0f;
  int scale = 0;
  int volume = 100;
  int shader = 0;
  std::string rom_dir = "src/ROM/games";
  std::string font;
#ifdef LEARNBOY_MOBILE
  int font_size = 15;
  int theme = 0;
  int opacity = 80;
  int link_view = 0;
  UIControl place[2][UI_CONTROLS];
#else
  int font_size = 13;
#endif
  float text[3] = {0.95f, 0.95f, 0.95f};
  KeyMap keys = Keys_default();
};

extern UISetting g_ui;
void Setting_load();
void Setting_save();

enum class Pick { None, Rom, RomFolder, ImportSave, ExportSave, ListImport, ListExport, Font, RomFiles };
void Dialog_open(Pick what, SDL_Window *win, const std::string &start = "");
Pick Dialog_poll(std::string& path);
