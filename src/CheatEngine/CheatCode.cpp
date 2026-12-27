#include "CheatCode.h"
#include <cctype>
#include <cstdio>

namespace {
int nibble(char c) { return c <= '9' ? c - '0' : c - 'A' + 10; }
  
  uint8_t byteAt(const std::string &d, size_t hi, size_t lo) {
    return (uint8_t)((nibble(d[hi]) << 4) | nibble(d[lo]));
  }

  bool decodeGameGenie(const std::string &d, CheatCode &c, std::string &err) {
    c.type = CheatType::Gamegenie;
    c.val = byteAt(d, 0, 1);
    c.add = (uint16_t)(((nibble(d[5]) ^ 0xF) << 12) | (nibble(d[2]) << 8) |
                       (nibble(d[3]) << 4) | nibble(d[4]));
    if (c.add >= 0x8000) {
      char msg[80];
      std::snprintf(msg, sizeof(msg), "Decodes to $%04X, which is outside the ROM (0000-7FFF)", c.add);
      err = msg;
      return false;
    }
    c.txt = d.substr(0, 3) + "-" + d.substr(3, 3);
    if (d.size() == 9) {
      const uint8_t stored = byteAt(d, 6, 8);
      c.HasComp = true;
      c.comp = (uint8_t)(((stored >> 2) | (stored << 6)) ^ 0xBA);
      c.txt += "-" + d.substr(6, 3);
    }
    return true;
  }

  bool decodeGameShark(const std::string &d, CheatCode &c, std::string &err) {
    c.type = CheatType::GameShark;
    const uint8_t type = byteAt(d, 0, 1);
    c.val = byteAt(d, 2, 3);
    c.add = (uint16_t)((byteAt(d, 6, 7) << 8) | byteAt(d, 4, 5));
    char msg[96];
    const bool sramBankType = type <= 0x0F || (type & 0xF0) == 0x80;
    const bool wramBankType = type >= 0x90 && type <= 0x97;
    if (!sramBankType && !wramBankType) {
      std::snprintf(msg, sizeof(msg), "Unsupported GameShark type %02X (use 01, 8x or 9x)", type);
      err = msg;
      return false;
    }
    if (c.add < 0xA000 || c.add > 0xDFFF) {
      std::snprintf(msg, sizeof(msg), "Address $%04X is not cartridge RAM or work RAM (A000-DFFF)", c.add);
      err = msg;
      return false;
    }
    if (c.add < 0xC000) {
      if (wramBankType) {
	std::snprintf(msg, sizeof(msg), "Type %02X picks a WRAM bank, but $%04X is cartridge RAM", type, c.add);
	err = msg;
	return false;
      }
      c.bank = type & 0x0F;
    } else if (c.add >= 0xD000 && wramBankType) {
      c.bank = type & 0x07;
    }
    c.txt = d;
    return true;
  }

} // namespace

bool CheatCode_parse(const std::string &input, CheatCode &out,
                     std::string &err) {
  std::string digits;
  std::string dashes;
  for (const char raw : input) {
    const unsigned char ch = (unsigned char)raw;
    if (std::isspace(ch))
      continue;
    if (ch == '-') {
      dashes += (char)('0' + (digits.size() < 10 ? digits.size() : 10));
      continue;
    }
    if (!std::isxdigit(ch)) {
      err = std::isprint(ch) ? std::string("'") + raw + "' is not a hex digit (0-9, A-F)"
                               : std::string("Only 0-9, A-F and dashes are allowed");
      return false;
    }
    digits += (char)std::toupper(ch);
  }
  const size_t n = digits.size();
  if (n == 0) {
    err = "Enter a Game Genie or GameShark code";
    return false;
  }
  if (n != 6 && n != 8 && n != 9) {
    err = "Game Genie codes have 6 or 9 digits, GameShark codes have 8 (this has " +
            std::to_string(n) + ")";
    return false;
  }
  if (!dashes.empty()) {
    const bool grouped = (n == 6 && dashes == "3") || (n == 9 && dashes == "36");
    if (!grouped) {
      err = n == 8 ? "GameShark codes are written without dashes"
                     : "Game Genie codes are written ABC-DEF or ABC-DEF-GHI";
      return false;
    }
  }
  CheatCode cc;
  const bool ok = n == 8 ? decodeGameShark(digits, cc, err)
                         : decodeGameGenie(digits, cc, err);
  if (!ok)
    return false;
  out = cc;
  err.clear();
  return true;
}

std::string CheatCode_desc(const CheatCode &c) {
  char buf[112];
  if (c.type == CheatType::Gamegenie) {
    if (c.HasComp)
      std::snprintf(buf, sizeof(buf), "ROM $%04X: %02X is read as %02X", c.add, c.comp, c.val);
    else
      std::snprintf(buf, sizeof(buf), "ROM $%04X is read as %02X in every bank", c.add, c.val);
    return buf;
  }
  int len = std::snprintf(buf, sizeof(buf), "Writes %02X to $%04X every frame", c.val, c.add);
  if (c.bank >= 0)
    std::snprintf(buf + len, sizeof(buf) - (size_t)len, " (%s bank %d)",
                  c.add < 0xC000 ? "cart RAM" : "WRAM", c.bank);
  return buf;
}

const char *CheatType_name(CheatType type) {
  return type == CheatType::Gamegenie ? "GameGenie" : "GameShark";
}
