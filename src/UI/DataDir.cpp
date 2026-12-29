#include "DataDir.h"
#include "../Log/logger.h"
#include <SDL3/SDL.h>

namespace fs = std::filesystem;

static fs::path findDataDir() {
  char *raw = SDL_GetPrefPath("", "LearnBoy");
  fs::path now = raw ? raw : "learnboy_data";
  SDL_free(raw);
  if (now.filename().empty())
    now = now.parent_path();

  const fs::path old = now.parent_path() / "GBC" / "GBC";
  const fs::path half = now.parent_path() / "LearnBoy.copying";
  std::error_code ec;
  if (!fs::is_directory(old, ec) || (fs::exists(now, ec) && !fs::is_empty(now, ec)))
    return now;

  fs::remove_all(half, ec);
  fs::copy(old, half, fs::copy_options::recursive, ec);
  if (!ec)
    fs::remove(now, ec);
  if (!ec)
    fs::rename(half, now, ec);
  if (ec) {
    Log_WARN("could not copy your old data, still using " + old.string());
    return old;
  }
  Log_INFO("copied your saves and settings into " + now.string());
  return now;
}

fs::path DataDir() {
  static const fs::path dir = findDataDir();
  return dir;
}
