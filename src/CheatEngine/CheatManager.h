#pragma once
#include "CheatCode.h"
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct Cheat {
  uint32_t id = 0;
  std::string desc;
  CheatCode cc;
  bool en = true;
};

class CheatManager {
public:
  bool add(const std::string &cc, const std::string &description,
           std::string &error, bool enabled = true);
  bool update(uint32_t id, const std::string &cc,
              const std::string &description, std::string &error);
  bool rmv(uint32_t id);
  bool SetEnabled(uint32_t id, bool on);
  void SetAllEnabled(bool on);
  void clear();

  const std::vector<Cheat> &list() const { return cheats_; }
  const Cheat *find(uint32_t id) const;
  size_t enabled_count() const;

  uint8_t patchRom(uint16_t addr, uint8_t original) const {
    if (addr >= kRomWin || !hooked_[addr])
      return original;
    return patch_hooked(addr, original);
  }

  const std::vector<CheatCode> &ram_writes() const { return ram_writes_; }

  static std::string path_for_rom(const std::string &rom_path);
  void load(const std::string &path); 
  bool save() const;                  
  const std::string &path() const { return path_; }

private:
  static constexpr size_t kRomWin = 0x8000;

  uint8_t patch_hooked(uint16_t addr, uint8_t original) const;
  bool contains(const std::string &code_text, uint32_t ignore_id) const;
  Cheat *findMutable(uint32_t id);
  void rebuild();

  std::vector<Cheat> cheats_;
  std::vector<std::string> kept_lines_; // lines of the file we could not read, written back untouched
  std::vector<CheatCode> rom_patches_;  // enabled Game Genie codes
  std::vector<CheatCode> ram_writes_;   // enabled GameShark codes
  std::bitset<kRomWin> hooked_;      // ROM addresses with at least one patch
  uint32_t next_id_ = 1;
  std::string path_;
  
};
