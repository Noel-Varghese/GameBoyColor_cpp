#include "SaveStore.h"
#include "../ARCHIVE/Archive.h"
#include "../Log/logger.h"
#include <algorithm>
#include <cctype>
#include <ctime>
#include <fstream>
#include <sstream>

#ifdef LEARNBOY_MOBILE
#include "../../PLATFORM/Mobile.h"
#endif
namespace fs = std::filesystem;

namespace {
const std::string kBackupMark = " (backup ";
#ifdef LEARNBOY_MOBILE
const std::string kKeptIn = "under Older copies";
#else
const std::string kKeptIn = "in SAV/BCK";
#endif
constexpr uintmax_t kExtraBytes = 128 * 1024;
constexpr int kStateSlots = 10;

std::string lower(std::string s) {
  for (char &c : s)
    c = (char)std::tolower((unsigned char)c);
  return s;
}

bool same_name(const std::string &a, const std::string &b) { return lower(a) == lower(b); }

bool bad_char(char c) {
  return (unsigned char)c < 32 || std::string("/\\:*?\"<>|").find(c) != std::string::npos;
}

std::string clean(std::string name) {
  for (char &c : name)
    if (bad_char(c))
      c = '_';
  while (!name.empty() && name.front() == '.')
    name.erase(name.begin());
  return name.empty() ? "game" : name;
}

std::string without_backup_mark(const std::string &stem) {
  const size_t at = stem.rfind(kBackupMark);
  return at == std::string::npos ? stem : stem.substr(0, at);
}

bool read_file(const fs::path &path, std::vector<char> &out) {
  std::ifstream in(path, std::ios::binary);
  if (!in)
    return false;
  out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return !in.bad();
}

bool write_file(const fs::path &path, const std::vector<char> &data) {
  const fs::path temp = path.string() + ".tmp";
  std::ofstream out(temp, std::ios::binary | std::ios::trunc);
  out.write(data.data(), (std::streamsize)data.size());
  out.close();
  std::error_code ec;
  if (!out.fail())
    fs::rename(temp, path, ec);
  if (out.fail() || ec) {
    fs::remove(temp, ec);
    return false;
  }
  return true;
}

std::string now_text() {
  const std::time_t now = std::time(nullptr);
  char text[32] = "";
  std::strftime(text, sizeof(text), "%Y-%m-%d %H-%M-%S", std::localtime(&now));
  return text;
}
} // namespace

SaveStore::SaveStore(fs::path root) : root_(std::move(root)) {
  std::error_code ec;
  fs::create_directories(backup_dir(), ec);
  fs::create_directories(state_dir(), ec);
  load_index();
}

uint64_t SaveStore::hash_rom(const std::string &rom) {
  uint64_t hash = 0xcbf29ce484222325ULL;
  if (archive::is_archive(rom)) {
    std::vector<uint8_t> data;
    std::string why;
    if (!archive::extract(rom, data, why) || data.size() < 0x150)
      return 0;
    for (uint8_t byte : data)
      hash = (hash ^ byte) * 0x100000001b3ULL;
    return hash;
  }
  std::ifstream in(rom, std::ios::binary);
  if (!in)
    return 0;
  char block[65536];
  size_t total = 0;
  while (in.read(block, sizeof(block)) || in.gcount() > 0) {
    for (std::streamsize i = 0; i < in.gcount(); i++)
      hash = (hash ^ (uint8_t)block[i]) * 0x100000001b3ULL;
    total += (size_t)in.gcount();
  }
  return total < 0x150 ? 0 : hash;
}

bool SaveStore::open(const std::string &rom, int slot, Paths &out) {
  const uint64_t hash = hash_rom(rom);
  if (!hash)
    return false;
  const std::string rom_name = clean(fs::path(rom).filename().string());

  auto found = std::find_if(games_.begin(), games_.end(),
                            [&](const Game &g) { return g.hash == hash && g.slot == slot; });
  if (found == games_.end()) {
    std::string base = clean(fs::path(rom).stem().string());
    if (slot > 1)
      base += ".p" + std::to_string(slot);
    auto taken = [&](const std::string &name) {
      return std::any_of(games_.begin(), games_.end(), [&](const Game &g) {
        return same_name(g.sav, name + ".sav") || same_name(g.state, name);
      });
    };
    std::string name = base;
    for (int n = 2; taken(name); n++)
      name = base + " (" + std::to_string(n) + ")";

    games_.push_back({hash, slot, 0, name + ".sav", name, rom_name});
    found = games_.end() - 1;
    bring_old_files(rom, *found);
    write_index();
  } else if (found->rom != rom_name) {
    found->rom = rom_name;
    write_index();
  }

  out.sav = (sav_dir() / found->sav).string();
  out.states = (state_dir() / (found->state + ".state")).string();
  return true;
}

void SaveStore::bring_old_files(const std::string &rom, const Game &game) const {
  std::string ending = ".sav";
  if (game.slot > 1)
    ending = ".p" + std::to_string(game.slot) + ".sav";
  const fs::path old_sav = fs::path(rom).replace_extension(ending);
  const fs::path new_sav = sav_dir() / game.sav;
  std::error_code ec;
  if (!fs::exists(new_sav, ec) && fs::exists(old_sav, ec)) {
    fs::copy_file(old_sav, new_sav, ec);
    if (!ec)
      Log_INFO("copied your old save into " + new_sav.string());
  }
  for (int i = 1; i <= kStateSlots; i++) {
    const std::string number = ".ss" + std::to_string(i);
    const fs::path from = fs::path(old_sav).replace_extension(number);
    const fs::path to = state_dir() / (game.state + number);
    if (fs::exists(from, ec) && !fs::exists(to, ec))
      fs::copy_file(from, to, ec);
  }
}

void SaveStore::remember_size(const std::string &sav, size_t bytes) {
  const std::string file = fs::path(sav).filename().string();
  for (Game &g : games_)
    if (g.sav == file && g.size != bytes) {
      g.size = bytes;
      write_index();
    }
}

const SaveStore::Game *SaveStore::by_sav(const std::string &file) const {
  for (const Game &g : games_)
    if (g.sav == file)
      return &g;
  return nullptr;
}

const SaveStore::Game *SaveStore::by_state(const std::string &name) const {
  for (const Game &g : games_)
    if (g.state == name)
      return &g;
  return nullptr;
}

static std::vector<SaveStore::File> list_sav_files(const fs::path &dir) {
  std::vector<SaveStore::File> files;
  std::error_code ec;
  for (const auto &entry : fs::directory_iterator(dir, ec)) {
    if (!entry.is_regular_file(ec) || lower(entry.path().extension().string()) != ".sav")
      continue;
    const uintmax_t size = entry.file_size(ec);
    files.push_back({entry.path(), entry.path().filename().string(), "", ec ? 0 : size});
  }
  std::sort(files.begin(), files.end(),
            [](const SaveStore::File &a, const SaveStore::File &b) { return a.name < b.name; });
  return files;
}

std::vector<SaveStore::File> SaveStore::saves() const {
  std::vector<File> files = list_sav_files(sav_dir());
  for (File &f : files)
    if (const Game *g = by_sav(f.name))
      f.game = g->slot > 1 ? g->rom + " (player " + std::to_string(g->slot) + ")" : g->rom;
  return files;
}

std::vector<SaveStore::File> SaveStore::backups() const {
  std::vector<File> files = list_sav_files(backup_dir());
  for (File &f : files)
    if (const Game *g = by_state(without_backup_mark(f.path.stem().string())))
      f.game = g->rom;
  return files;
}

fs::path SaveStore::before_load_path(const std::string &states) const {
  return backup_dir() / (fs::path(states).stem().string() + kBackupMark + "before load).sav");
}

bool SaveStore::backup(const fs::path &sav, std::string &message) const {
  std::error_code ec;
  if (!fs::exists(sav, ec))
    return true;
  const Game *g = by_sav(sav.filename().string());
  const std::string owner = g ? g->state : sav.stem().string();
  std::vector<char> current, kept;
  if (read_file(sav, current))
    for (const File &f : list_sav_files(backup_dir())) {
      const std::string stem = f.path.stem().string();
      if (without_backup_mark(stem) == owner && stem != owner + kBackupMark + "before load)" &&
          f.size == current.size() && read_file(f.path, kept) && kept == current)
        return true;
    }
  const std::string base = owner + kBackupMark + now_text();
  fs::path copy = backup_dir() / (base + ").sav");
  for (int n = 2; fs::exists(copy, ec); n++)
    copy = backup_dir() / (base + " " + std::to_string(n) + ").sav");
  fs::copy_file(sav, copy, ec);
  if (ec)
    message = "Could not make a backup, nothing was changed";
  return !ec;
}

bool SaveStore::import(const fs::path &sav, const fs::path &from, std::string &message) {
  const std::string current_name = sav.filename().string();
  const Game *game = by_sav(current_name);
  if (!game) {
    message = "That save is not linked to a game";
    return false;
  }
  std::error_code ec;
  const uintmax_t size = fs::file_size(from, ec);
  std::vector<char> data;
  if (ec || size == 0 || size < game->size || size > game->size + kExtraBytes || !read_file(from, data)) {
    message = "Not a valid save for this game";
    return false;
  }

  const std::string base = clean(without_backup_mark(from.stem().string()));
  auto taken = [&](const std::string &file) {
    if (file == current_name)
      return false;
    for (const Game &g : games_)
      if (same_name(g.sav, file))
        return true;
    std::error_code exists_error;
    return fs::exists(sav_dir() / file, exists_error) &&
           !fs::equivalent(sav_dir() / file, from, exists_error);
  };
  std::string name = base + ".sav";
  for (int n = 2; taken(name); n++)
    name = base + " (" + std::to_string(n) + ").sav";

  const fs::path current = sav_dir() / current_name;
  if (!backup(current, message))
    return false;
  if (!write_file(sav_dir() / name, data)) {
    message = "Could not write the imported save";
    return false;
  }
  if (name != current_name && !fs::equivalent(current, sav_dir() / name, ec))
    fs::remove(current, ec);
  for (Game &g : games_)
    if (g.sav == current_name)
      g.sav = name;
  write_index();
  message = "Imported " + name + ". The old save is " + kKeptIn;
  return true;
}

bool SaveStore::export_to(const fs::path &sav, fs::path to, std::string &message) const {
  if (!to.has_extension())
    to += ".sav";
  std::error_code ec;
  const fs::path folder = to.has_parent_path() ? to.parent_path() : fs::path(".");
  if (fs::equivalent(folder, sav_dir(), ec) || fs::equivalent(folder, backup_dir(), ec)) {
    message = "Pick a folder outside SAV to export to";
    return false;
  }
  fs::copy_file(sav, to, fs::copy_options::overwrite_existing, ec);
  message = ec ? "Export failed: " + ec.message() : "Exported to " + to.string();
#ifdef LEARNBOY_MOBILE
  if (!ec) {
    platform::file_written(to.string());
    message = "Exported " + to.filename().string();
  }
#endif
  return !ec;
}

bool SaveStore::rename(const fs::path &sav, std::string name, std::string &message) {
  if (name.size() > 4 && lower(name.substr(name.size() - 4)) == ".sav")
    name.resize(name.size() - 4);
  if (name.empty() || name.size() > 100 || name.front() == '.' ||
      std::any_of(name.begin(), name.end(), bad_char) || name.find(kBackupMark) != std::string::npos) {
    message = "That name cannot be used";
    return false;
  }
  const std::string old_name = sav.filename().string(), new_name = name + ".sav";
  const fs::path to = sav_dir() / new_name;
  std::error_code ec;
  bool taken = fs::exists(to, ec) && !fs::equivalent(to, sav, ec);
  for (const Game &g : games_)
    taken = taken || (g.sav != old_name && same_name(g.sav, new_name));
  if (taken) {
    message = "That name is already used";
    return false;
  }
  fs::rename(sav, to, ec);
  if (ec) {
    message = "Rename failed: " + ec.message();
    return false;
  }
  for (Game &g : games_)
    if (g.sav == old_name)
      g.sav = new_name;
  write_index();
  message = "Renamed to " + new_name;
  return true;
}

bool SaveStore::remove(const fs::path &sav, std::string &message) {
  if (!backup(sav, message))
    return false;
  std::error_code ec;
  fs::remove(sav, ec);
  message = ec ? "Delete failed: " + ec.message() : "Deleted. A copy is " + kKeptIn;
  return !ec;
}

fs::path SaveStore::restore_target(const fs::path &backup_file) const {
  const std::string name = without_backup_mark(backup_file.stem().string());
  const Game *g = by_state(name);
  return sav_dir() / (g ? g->sav : name + ".sav");
}

bool SaveStore::restore(const fs::path &backup_file, std::string &message) {
  std::vector<char> data;
  if (!read_file(backup_file, data) || data.empty()) {
    message = "That backup cannot be read";
    return false;
  }
  const fs::path target = restore_target(backup_file);
  if (!backup(target, message))
    return false;
  if (!write_file(target, data)) {
    message = "Could not restore the backup";
    return false;
  }
  message = "Restored " + target.filename().string();
  return true;
}

bool SaveStore::erase_backup(const fs::path &backup_file, std::string &message) {
  std::error_code ec;
  fs::remove(backup_file, ec);
  message = ec ? "Delete failed: " + ec.message() : "Backup deleted";
  return !ec;
}

void SaveStore::load_index() {
  std::ifstream in(root_ / "games.idx");
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream fields(line);
    std::string hash, slot, size;
    Game g;
    if (!std::getline(fields, hash, '\t') || !std::getline(fields, slot, '\t') ||
        !std::getline(fields, size, '\t') || !std::getline(fields, g.sav, '\t') ||
        !std::getline(fields, g.state, '\t') || !std::getline(fields, g.rom))
      continue;
    std::istringstream h(hash), s(slot), z(size);
    if (!(h >> std::hex >> g.hash) || !(s >> g.slot) || !(z >> g.size))
      continue;
    if (g.sav != fs::path(g.sav).filename().string() || g.state != fs::path(g.state).filename().string())
      continue;
    games_.push_back(g);
  }
}

void SaveStore::write_index() const {
  std::ostringstream out;
  for (const Game &g : games_)
    out << std::hex << g.hash << std::dec << '\t' << g.slot << '\t' << g.size << '\t' << g.sav << '\t'
        << g.state << '\t' << g.rom << '\n';
  const std::string text = out.str();
  if (!write_file(root_ / "games.idx", std::vector<char>(text.begin(), text.end())))
    Log_WARN("could not write the game list in " + root_.string());
}
