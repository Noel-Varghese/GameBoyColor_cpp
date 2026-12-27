#pragma once
#include <cstdint>
#include <string>

/*
  One Game Genie or GameShark code, decoded.

  Game Genie  ABC-DEF or ABC-DEF-GHI  (patches what the cartridge ROM puts on
  the bus) AB        new byte
  FCDE      ROM address, with F inverted
  GI        byte that must be there, XORed with 0xBA and rotated left by two
  H         unused

  GameShark   TTVVLLHH  (re-writes a byte of RAM once per frame)
    TT        bank: 01 is the usual value, 8x names a cartridge RAM bank, 9x a
WRAM bank
    VV        value to write
    LLHH      address, low byte first (A000-DFFF)
*/

enum class CheatType : uint8_t { Gamegenie, GameShark };

struct CheatCode {
  CheatType type = CheatType::Gamegenie;
  uint16_t add = 0;
  uint8_t val = 0;
  bool HasComp = false;
  uint8_t comp = 0;
  int bank = -1;
  std::string txt;
};


bool CheatCode_parse(const std::string &input, CheatCode &out, std::string &error);
std::string CheatCode_desc(const CheatCode &code);
const char *CheatType_name(CheatType type);
