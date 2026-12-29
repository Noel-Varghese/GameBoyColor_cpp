#pragma once
#include <string>
struct SDL_Window;

struct UISetting {
  float accent[3] = {1.0f, 0.82f, 0.15f};
  float bright = 1.0f;
  int scale = 0;
  int volume = 100;
  int shader = 0;
  std::string rom_dir = "src/ROM/games";
};

extern UISetting g_ui;
void Setting_load();
void Setting_save();

enum class Pick { None, Rom, RomFolder, ImportSave, ExportSave, ListImport, ListExport };
void Dialog_open(Pick what, SDL_Window *win, const std::string &start = "");
Pick Dialog_poll(std::string& path);
