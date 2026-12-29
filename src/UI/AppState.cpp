#include "AppState.h"
#include "../Video/Shaders.h"
#include <SDL3/SDL.h>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <vector>

UISetting g_ui;

static std::string settingFile() {
  char *dir = SDL_GetPrefPath("GBC", "GBC");
  std::string file = std::string(dir ? dir : "") + "settings.txt";
  SDL_free(dir);
  return file;
}

void Setting_load() {
  std::ifstream f(settingFile());
  if (!f) return;
  UISetting s;
  std::string line;
  std::vector<std::string> plain;  
  bool keyed = false;
  while (std::getline(f, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t eq = line.find('=');
    if (eq == std::string::npos) { plain.push_back(line); continue; }
    keyed = true;
    const std::string key = line.substr(0, eq), val = line.substr(eq + 1);
    std::istringstream in(val);
    if (key == "accent") in >> s.accent[0] >> s.accent[1] >> s.accent[2];
    else if (key == "bright") in >> s.bright;
    else if (key == "scale") in >> s.scale;
    else if (key == "volume") in >> s.volume;
    else if (key == "shader") in >> s.shader;
    else if (key == "rom_dir") s.rom_dir = val;
  }
  if (!keyed && !plain.empty()) {   
    std::istringstream in(plain[0]);
    in >> s.accent[0] >> s.accent[1] >> s.accent[2] >> s.bright;
    if (plain.size() >= 2) s.rom_dir = plain.back();
  }
  for (float& c : s.accent) c = c < 0.0f ? 0.0f : (c > 1.0f ? 1.0f : c);
  if (s.bright < 0.5f || s.bright > 1.5f) s.bright = 1.0f;
  if (s.scale < 0 || s.scale > 2) s.scale = 0;
  if (s.shader < 0 || s.shader >= SHADER_COUNT) s.shader = 0;
  if (s.volume < 0 || s.volume > 100) s.volume = 100;
  std::error_code ec;
  if (!std::filesystem::is_directory(s.rom_dir, ec)) s.rom_dir = UISetting().rom_dir;
  g_ui = s;
}

void Setting_save() {
  std::ofstream f(settingFile());
  f << "accent=" << g_ui.accent[0] << ' ' << g_ui.accent[1] << ' ' << g_ui.accent[2] << '\n'
    << "bright=" << g_ui.bright << '\n'
    << "scale=" << g_ui.scale << '\n'
    << "volume=" << g_ui.volume << '\n'
    << "shader=" << g_ui.shader << '\n'
    << "rom_dir=" << g_ui.rom_dir << '\n';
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
  case Pick::ListImport:
  case Pick::ImportSave: SDL_ShowOpenFileDialog(onPicked, ud, win, sav, 1, at, false); break;
  case Pick::ListExport:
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
