#include "AppState.h"
#include <SDL3/SDL.h>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>

UISetting g_ui;

static std::string settingFile() {
  char *dir = SDL_GetPrefPath("GBC", "GBC");
  std::string file = std::string(dir ? dir : "") + "settings.txt";
  SDL_free(dir);
  return file;
}

void Setting_load() {
  std::ifstream f(settingFile());
  if (!f)
    return;
  UISetting s;
  std::string line;
  std::getline(f, line);
  std::istringstream(line) >> s.accent[0] >> s.accent[1] >> s.accent[2] >>
      s.bright;
  std::getline(f, s.rom_dir);
  if (f)
    g_ui = s;
}

void Setting_save() {
  std::ofstream f(settingFile());
  f << g_ui.accent[0] << ' ' << g_ui.accent[1] << ' ' << g_ui.accent[2] << ' '
    << g_ui.bright << '\n' << g_ui.rom_dir << '\n';
}

static std::mutex dialog_lock;
static Pick done = Pick::None;
static std::string done_path;

static void SDLCALL onPicked(void *ud, const char *const *files, int) {
  if (!files) { SDL_Log("file dialog error: %s", SDL_GetError()); return; }
  if (!files[0]) return;   
  std::lock_guard<std::mutex> guard(dialog_lock);
  done = static_cast<Pick>(reinterpret_cast<intptr_t>(ud));
  done_path = files[0];
}

void Dialog_open(Pick what, SDL_Window* win, const std::string& start) {
  static const SDL_DialogFileFilter rom[] = {{"Game Boy ROMs", "gb;gbc"}};
  static const SDL_DialogFileFilter sav[] = {{"Save files", "sav"}};
  void* ud = reinterpret_cast<void*>(static_cast<intptr_t>(what));
  std::error_code ec;
  const std::string full = start.empty() ? "" : std::filesystem::absolute(start, ec).string();
  const char* at = full.empty() ? nullptr : full.c_str();
  switch (what) {
  case Pick::Rom:        SDL_ShowOpenFileDialog(onPicked, ud, win, rom, 1, at, false); break;
  case Pick::RomFolder:  SDL_ShowOpenFolderDialog(onPicked, ud, win, at, false); break;
  case Pick::ImportSave: SDL_ShowOpenFileDialog(onPicked, ud, win, sav, 1, at, false); break;
  case Pick::ExportSave: SDL_ShowSaveFileDialog(onPicked, ud, win, sav, 1, at); break;
  default: break;
  }
}

Pick Dialog_poll(std::string& path) {
  std::lock_guard<std::mutex> guard(dialog_lock);
  const Pick what = done;
  if (what != Pick::None) path = done_path;
  done = Pick::None;
  return what;
}
