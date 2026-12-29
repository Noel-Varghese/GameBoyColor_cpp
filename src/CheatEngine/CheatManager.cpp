#include "CheatManager.h"
#include "../Log/logger.h"
#include <cctype>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace {
const char *const kHeader = "# LearnBoy cheats: enabled<TAB>code<TAB>description";
const char *const kOldHeader = "# GBC cheats: enabled<TAB>code<TAB>description";

std::string tidy(const std::string &in) {
  std::string out = in;
  for (char &c : out)
    if (std::iscntrl((unsigned char)c))
      c = ' ';
  const size_t first = out.find_first_not_of(' ');
  if (first == std::string::npos)
    return "";
  return out.substr(first, out.find_last_not_of(' ') - first + 1);
}
} // namespace

bool CheatManager::contains(const std::string &code_text,
                            uint32_t ignore_id) const {
  for (const Cheat &c : cheats_)
    if (c.id != ignore_id && c.cc.txt == code_text)
      return true;
  return false;
}

bool CheatManager::add(const std::string &code, const std::string &description,
                       std::string &error, bool enabled) {
  Cheat cheat;
  if (!CheatCode_parse(code, cheat.cc, error))
    return false;
  if (contains(cheat.cc.txt, 0)) {
    error = "That code is already in the list";
    return false;
  }
  cheat.id = next_id_++;
  cheat.desc = tidy(description);
  cheat.en = enabled;
  cheats_.push_back(cheat);
  rebuild();
  return true;
}

bool CheatManager::update(uint32_t id, const std::string &code,
                          const std::string &desc, std::string &err) {
  Cheat *cheat = findMutable(id);
  if (!cheat) {
    err = "That cheat no longer exists";
    return false;
  }
  CheatCode parsed;
  if (!CheatCode_parse(code, parsed, err))
    return false;
  if (contains(parsed.txt, id)) {
    err = "That code is already in the list";
    return false;
  }
  cheat->cc = parsed;
  cheat->desc = tidy(desc);
  rebuild();
  return true;
}

bool CheatManager::rmv(uint32_t id) {
  for (size_t i = 0; i < cheats_.size(); i++) {
    if (cheats_[i].id != id)
      continue;
    cheats_.erase(cheats_.begin() + (std::ptrdiff_t)i);
    rebuild();
    return true;
  }
  return false;
}

bool CheatManager::SetEnabled(uint32_t id, bool on) {
  Cheat *cheat = findMutable(id);
  if (!cheat)
    return false;
  cheat->en = on;
  rebuild();
  return true;
}

void CheatManager::SetAllEnabled(bool on) {
  for (Cheat &c : cheats_)
    c.en = on;
  rebuild();
}

void CheatManager::clear() {
  cheats_.clear();
  kept_lines_.clear();
  path_.clear();
  rebuild();
}

Cheat *CheatManager::findMutable(uint32_t id) {
  for (Cheat &c : cheats_)
    if (c.id == id)
      return &c;
  return nullptr;
}

const Cheat *CheatManager::find(uint32_t id) const {
  return const_cast<CheatManager *>(this)->findMutable(id);
}

size_t CheatManager::enabled_count() const {
  return rom_patches_.size() + ram_writes_.size();
}

void CheatManager::rebuild() {
  rom_patches_.clear();
  ram_writes_.clear();
  hooked_.reset();
  for (const Cheat &c : cheats_) {
    if (!c.en)
      continue;
    if (c.cc.type == CheatType::Gamegenie) {
      rom_patches_.push_back(c.cc);
      hooked_.set(c.cc.add);
    } else {
      ram_writes_.push_back(c.cc);
    }
  }
}

uint8_t CheatManager::patch_hooked(uint16_t addr, uint8_t original) const{
  for (const CheatCode &c : rom_patches_)
    if (c.add == addr && (!c.HasComp || c.comp == original))
      return c.val;
  return original;
}

std::string CheatManager::path_for_rom(const std::string &rom_path) {
  std::filesystem::path p(rom_path);
  p.replace_extension(".cht");
  return p.string();
}

void CheatManager::load(const std::string &pth) {
  clear();
  path_ = pth;
  std::error_code ec;
  if (!std::filesystem::exists(pth, ec))
    return;
  std::ifstream f(pth, std::ios::binary);
  if (!f) {
    Log_WARN("could not read the cheat file, it will be left alone: " + pth);
    path_.clear();
    return;
  }
  std::string line;
  while (std::getline(f, line)) {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.empty() || line == kHeader || line == kOldHeader)
      continue;
    bool ok = false;
    std::string error = "expected enabled<TAB>code<TAB>description";
    if (line.size() > 2 && (line[0] == '0' || line[0] == '1') && line[1] == '\t') {
      const size_t tab = line.find('\t', 2);
      const std::string code = line.substr(2, tab == std::string::npos ? tab : tab - 2);
      const std::string desc = tab == std::string::npos ? "" : line.substr(tab + 1);
      ok = add(code, desc, error, line[0] == '1');
    }
    if (!ok) {
      kept_lines_.push_back(line);
      if (line[0] != '#')
        Log_WARN("cheat file line skipped (" + error + "): " + line);
    }
  }
}

bool CheatManager::save() const {
  if (path_.empty())
    return false;
  const std::string temp = path_ + ".tmp";
  std::error_code ec;
  {
    std::ofstream f(temp, std::ios::binary | std::ios::trunc);
    f << kHeader << '\n';
    for (const std::string &line : kept_lines_)
      f << line << '\n';
    for (const Cheat &c : cheats_)
      f << (c.en ? '1' : '0') << '\t' << c.cc.txt << '\t' << c.desc << '\n';
    f.close();
    if (f.fail()) {
      std::filesystem::remove(temp, ec);
      return false;
    }
  }
  std::filesystem::rename(temp, path_, ec); 
  if (ec) {
    std::filesystem::remove(temp, ec);
    return false;
  }
  return true;
}
