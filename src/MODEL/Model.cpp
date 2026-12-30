#include "Model.h"
#include <cstring>

static const ModelProfile kProfiles[] = {
  //            id            name    cgbHw  sgb    AF      BC      DE      HL      DE(cgb) HL(cgb) div     ppuDot P1    NR52
  {HwModel::DMG0, "dmg0", false, false, 0x0100, 0xFF13, 0x00C1, 0x8403, 0, 0, 0x1830, 66289, 0x00, 0xF1},
  {HwModel::DMG,  "dmg",  false, false, 0x01B0, 0x0013, 0x00D8, 0x014D, 0, 0, 0xABCC, 70165, 0x00, 0xF1},
  {HwModel::MGB,  "mgb",  false, false, 0xFFB0, 0x0013, 0x00D8, 0x014D, 0, 0, 0xABCC, 70165, 0x00, 0xF1},
  {HwModel::SGB,  "sgb",  false, true,  0x0100, 0x0014, 0x0000, 0xC060, 0, 0, 0xD860, 1, 0x30, 0xF0},
  {HwModel::SGB2, "sgb2", false, true,  0xFF00, 0x0014, 0x0000, 0xC060, 0, 0, 0xD850, 1, 0x30, 0xF0},
  {HwModel::CGB0, "cgb0", true,  false, 0x1180, 0x0000, 0x0008, 0x007C, 0xFF56, 0x000D, 0x2884, 65828, 0x30, 0xF1},
  {HwModel::CGB,  "cgb",  true,  false, 0x1180, 0x0000, 0x0008, 0x007C, 0xFF56, 0x000D, 0x2678, 65828, 0x30, 0xF1},
  {HwModel::CGBD, "cgbd", true,  false, 0x1180, 0x0000, 0x0008, 0x007C, 0xFF56, 0x000D, 0x2678, 65828, 0x30, 0xF1},
  {HwModel::CGBE, "cgbe", true,  false, 0x1180, 0x0000, 0x0008, 0x007C, 0xFF56, 0x000D, 0x2678, 65828, 0x30, 0xF1},
};

const ModelProfile &ModelFind(HwModel m) {
  for (const ModelProfile &p : kProfiles)
    if (p.id == m)
      return p;
  return kProfiles[1];
}

bool ModelParse(const std::string &name, HwModel &out) {
  for (const ModelProfile &p : kProfiles)
    if (name == p.name) { out = p.id; return true; }
  return false;
}


const char *ModelNames(){return "dmg0, dmg, mgb, sgb, sgb2, cgb0, cgb, cgbd, cgbe";}
