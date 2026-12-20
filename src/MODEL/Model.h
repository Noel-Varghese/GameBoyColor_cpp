#pragma once
#include <cstdint>
#include <string>

enum class HwModel : uint8_t { DMG0, DMG, MGB, SGB, SGB2, CGB0, CGB };

struct ModelProfile {
  HwModel id;
  const char *name;
  bool CGB_Hardware;
  bool SuperGameBoy;
  uint16_t AF, BC, DE, HL;
  uint16_t deCGBmode, hlCGBmode;
  uint16_t div_Counter;
  uint32_t ppu_Dot;
  uint8_t JoypadSelect;
  uint8_t NR52;
};

const ModelProfile &ModelGet();
void ModelSet(HwModel m);
bool ModelParse(const std::string &name, HwModel &out);
const char *ModelNames();
