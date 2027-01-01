#include "AppState.h"
#include "DataDir.h"
#include "../Video/Shaders.h"
#include <SDL3/SDL.h>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <vector>
#ifdef LEARNBOY_MOBILE
#include "../../PLATFORM/Mobile.h"
#endif

UISetting g_ui;

static std::string settingFile() { return (DataDir() / "settings.txt").string(); }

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
    else if (key == "font") s.font = val;
#ifndef LEARNBOY_MOBILE
    else if (key == "font_size") in >> s.font_size;
#endif
    else if (key == "text") in >> s.text[0] >> s.text[1] >> s.text[2];
    else if (key.rfind("key_", 0) == 0) {
      for (int i = 0; i < KeyMap::kButtons; i++)
        if (key.substr(4) == kButtonNames[i]) in >> s.keys.key[i][0] >> s.keys.key[i][1];
    }
#ifdef LEARNBOY_MOBILE
    else if (key == "theme") in >> s.theme;
    else if (key == "opacity") in >> s.opacity;
    else if (key == "link_view") in >> s.link_view;
    else if (key.rfind("place_", 0) == 0) {
      int side = -1, i = -1;
      if (std::sscanf(key.c_str(), "place_%d_%d", &side, &i) == 2 && side >= 0 && side < 2 && i >= 0 && i < UI_CONTROLS)
        in >> s.place[side][i].x >> s.place[side][i].y >> s.place[side][i].size;
    }
#endif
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
  if (s.font_size < UI_FONT_MIN || s.font_size > UI_FONT_MAX) s.font_size = UISetting().font_size;
  for (float& c : s.text) c = c < 0.0f ? 0.0f : (c > 1.0f ? 1.0f : c);
  if (s.font.find_first_of("/\\") != std::string::npos) s.font.clear();
  for (auto &row : s.keys.key)
    for (int &code : row)
      if (code && !Keys_allowed(code)) code = 0;
#ifdef LEARNBOY_MOBILE
  if (s.theme < 0 || s.theme >= UI_THEMES) s.theme = 0;
  if (s.link_view < 0 || s.link_view > 1) s.link_view = 0;
  if (s.opacity < 15 || s.opacity > 100) s.opacity = UISetting().opacity;
  for (auto &side : s.place)
    for (UIControl &c : side) {
      if (!(c.x >= 0.0f && c.x <= 1.0f && c.y >= 0.0f && c.y <= 1.0f)) c.x = c.y = -1.0f;
      if (!(c.size >= 0.6f && c.size <= 1.6f)) c.size = 1.0f;
    }
#endif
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
    << "rom_dir=" << g_ui.rom_dir << '\n'
    << "font=" << g_ui.font << '\n'
    << "font_size=" << g_ui.font_size << '\n'
    << "text=" << g_ui.text[0] << ' ' << g_ui.text[1] << ' ' << g_ui.text[2] << '\n';
  for (int i = 0; i < KeyMap::kButtons; i++)
    f << "key_" << kButtonNames[i] << '=' << g_ui.keys.key[i][0] << ' ' << g_ui.keys.key[i][1] << '\n';
#ifdef LEARNBOY_MOBILE
  f << "theme=" << g_ui.theme << '\n' << "opacity=" << g_ui.opacity << '\n' << "link_view=" << g_ui.link_view << '\n';
  for (int side = 0; side < 2; side++)
    for (int i = 0; i < UI_CONTROLS; i++) {
      const UIControl &c = g_ui.place[side][i];
      if (c.x >= 0.0f || c.size != 1.0f)
        f << "place_" << side << '_' << i << '=' << c.x << ' ' << c.y << ' ' << c.size << '\n';
    }
#endif
}

#ifdef LEARNBOY_MOBILE
void Dialog_open(Pick what, SDL_Window *, const std::string &start) {
  const std::filesystem::path root = DataDir();
  const std::string games = (root / "ROMS").string(), scratch = (root / "PICKED").string();
  const int id = static_cast<int>(what);
  switch (what) {
  case Pick::Rom:        platform::pick_file(id, games, "gb;gbc;zip;7z", false); break;
  case Pick::RomFolder:  platform::pick_folder(id, games, "gb;gbc;zip;7z"); break;
  case Pick::RomFiles:   platform::pick_file(id, games, "gb;gbc;zip;7z", true); break;
  case Pick::ListImport:
  case Pick::ImportSave: platform::pick_file(id, scratch, "sav", false); break;
  case Pick::ListExport:
  case Pick::ExportSave: platform::create_file(id, scratch, std::filesystem::path(start).filename().string()); break;
  case Pick::Font:       platform::pick_file(id, scratch, "ttf;otf", false); break;
  default: break;
  }
}

Pick Dialog_poll(std::string &path) {
  int what = 0;
  return platform::take_picked(what, path) ? static_cast<Pick>(what) : Pick::None;
}
#else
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
  static const SDL_DialogFileFilter rom[] = {{"Game Boy ROMs", "gb;gbc;zip;7z"}};
  static const SDL_DialogFileFilter sav[] = {{"Save files", "sav"}};
  static const SDL_DialogFileFilter font[] = {{"Fonts", "ttf;otf"}};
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
  case Pick::Font:       SDL_ShowOpenFileDialog(onPicked, ud, win, font, 1, at, false); break;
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
#endif
