#include "Fonts.h"
#include "DataDir.h"
#include "imgui.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

namespace fs = std::filesystem;

namespace {
constexpr uintmax_t kBiggestFont = 32 * 1024 * 1024;
std::map<std::string, ImFont *> loaded;

bool fontExtension(const fs::path &file) {
  std::string ext = file.extension().string();
  for (char &c : ext)
    c = (char)std::tolower((unsigned char)c);
  return ext == ".ttf" || ext == ".otf";
}

uint32_t bigEndian(const unsigned char *p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

bool wholeFont(const fs::path &file) {
  std::error_code ec;
  const uintmax_t size = fs::file_size(file, ec);
  if (ec || size < 1024 || size > kBiggestFont)
    return false;
  std::ifstream in(file, std::ios::binary);
  unsigned char head[12];
  if (!in.read((char *)head, sizeof head))
    return false;
  const std::string tag((char *)head, 4);
  if (tag != std::string("\0\1\0\0", 4) && tag != "OTTO" && tag != "true")
    return false;
  const int tables = head[4] << 8 | head[5];
  if (tables < 1 || tables > 512)
    return false;
  std::set<std::string> names;
  for (int i = 0; i < tables; i++) {
    unsigned char record[16];
    if (!in.read((char *)record, sizeof record))
      return false;
    if ((uint64_t)bigEndian(record + 8) + bigEndian(record + 12) > size)
      return false;
    names.insert(std::string((char *)record, 4));
  }
  for (const char *needed : {"cmap", "head", "hhea", "hmtx"})
    if (!names.count(needed))
      return false;
  return (names.count("glyf") && names.count("loca")) || names.count("CFF ");
}

bool looksLikeFont(const fs::path &file) { return fontExtension(file) && wholeFont(file); }

std::string niceName(std::string name) {
  for (const char *tail : {"-Regular", "-Medium"}) {
    const size_t at = name.rfind(tail);
    if (at != std::string::npos)
      name.erase(at);
  }
  std::replace(name.begin(), name.end(), '_', ' ');
  return name;
}

void addFolder(std::vector<FontEntry> &fonts, const fs::path &folder) {
  std::error_code ec;
  std::vector<FontEntry> found;
  for (const auto &entry : fs::directory_iterator(folder, ec)) {
    if (!looksLikeFont(entry.path()))
      continue;
    const std::string id = entry.path().filename().string();
    if (std::none_of(fonts.begin(), fonts.end(), [&](const FontEntry &f) { return f.id == id; }))
      found.push_back({id, niceName(entry.path().stem().string()), entry.path().string()});
  }
  std::sort(found.begin(), found.end(), [](const FontEntry &a, const FontEntry &b) { return a.name < b.name; });
  fonts.insert(fonts.end(), found.begin(), found.end());
}

ImFont *loadFile(const std::string &path) {
  ImGuiIO &io = ImGui::GetIO();
  const bool asserts = io.ConfigErrorRecoveryEnableAssert, log = io.ConfigErrorRecoveryEnableDebugLog,
             tooltip = io.ConfigErrorRecoveryEnableTooltip;
  io.ConfigErrorRecoveryEnableAssert = false;
  io.ConfigErrorRecoveryEnableDebugLog = false;
  io.ConfigErrorRecoveryEnableTooltip = false;
  ImFontConfig config;
  config.Flags |= ImFontFlags_NoLoadError;
  ImFont *font = io.Fonts->AddFontFromFileTTF(path.c_str(), 0.0f, &config);
  io.ConfigErrorRecoveryEnableAssert = asserts;
  io.ConfigErrorRecoveryEnableDebugLog = log;
  io.ConfigErrorRecoveryEnableTooltip = tooltip;
  return font;
}

ImFont *builtIn(float pixels) {
  const bool classic = std::fabs(pixels - 13.0f) < 0.01f;
  const std::string key = classic ? "\nclassic" : "\nvector";
  ImFont *&font = loaded[key];
  if (!font) {
    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    font = classic ? atlas->AddFontDefaultBitmap() : atlas->AddFontDefaultVector();
  }
  return font;
}
}

std::vector<FontEntry> Fonts_list() {
  std::vector<FontEntry> fonts = {{"", "Pixel (classic)", ""}};
  const char *base = SDL_GetBasePath();
  addFolder(fonts, fs::path(base ? base : "") / "assets" / "fonts");
  addFolder(fonts, DataDir() / "FONTS");
  return fonts;
}

bool Fonts_add(const std::string &file, std::string &id, std::string &message) {
  const fs::path from(file);
  if (!fontExtension(from)) {
    message = "That is not a .ttf or .otf font";
    return false;
  }
  if (!wholeFont(from)) {
    message = "That font file is damaged";
    return false;
  }
  const fs::path to = DataDir() / "FONTS" / from.filename();
  std::error_code ec;
  fs::create_directories(to.parent_path(), ec);
  if (!fs::equivalent(from, to, ec))
    fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
  if (!fs::exists(to, ec)) {
    message = "Could not copy the font";
    return false;
  }
  loaded.erase(to.filename().string());
  if (!(loaded[to.filename().string()] = loadFile(to.string()))) {
    loaded.erase(to.filename().string());
    fs::remove(to, ec);
    message = "That font file is damaged";
    return false;
  }
  id = to.filename().string();
  message = "Added " + niceName(to.stem().string());
  return true;
}

bool Fonts_use(const std::string &id, float pixels) {
  ImFont *font = nullptr;
  if (!id.empty()) {
    const auto known = loaded.find(id);
    if (known != loaded.end())
      font = known->second;
    else
      for (const FontEntry &entry : Fonts_list())
        if (entry.id == id && (font = loadFile(entry.path)))
          loaded[id] = font;
  }
  ImGui::GetIO().FontDefault = font ? font : builtIn(pixels);
  return id.empty() || font;
}
