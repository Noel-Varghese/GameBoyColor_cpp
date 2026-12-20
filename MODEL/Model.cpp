#include "Model.h"
#include <cstring>

static const ModelProfile kProfiles[] = {
  //            id            name    cgbHw  sgb    AF      BC      DE      HL      DE(cgb) HL(cgb) div     ppuDot P1    NR52
  {HwModel::DMG0, "dmg0", false, false, 0x0100, 0xFF13, 0x00C1, 0x8403, 0, 0, 0x182C, 66288, 0x00, 0xF1},
  {HwModel::DMG,  "dmg",  false, false, 0x01B0, 0x0013, 0x00D8, 0x014D, 0, 0, 0xABC8, 0, 0x00, 0xF1},
  {HwModel::MGB,  "mgb",  false, false, 0xFFB0, 0x0013, 0x00D8, 0x014D, 0, 0, 0xABC8, 0, 0x00, 0xF1},
  {HwModel::SGB,  "sgb",  false, true,  0x0100, 0x0014, 0x0000, 0xC060, 0, 0, 0xD85C, 0, 0x30, 0xF0},
  {HwModel::SGB2, "sgb2", false, true,  0xFF00, 0x0014, 0x0000, 0xC060, 0, 0, 0xD84C, 0, 0x30, 0xF0},
  {HwModel::CGB0, "cgb0", true,  false, 0x1180, 0x0000, 0x0008, 0x007C, 0xFF56, 0x000D, 0x2880, 0, 0x30, 0xF1},
  {HwModel::CGB,  "cgb",  true,  false, 0x1180, 0x0000, 0x0008, 0x007C, 0xFF56, 0x000D, 0x2674, 0, 0x30, 0xF1},
};

static const ModelProfile *curr = &kProfiles[1];
const ModelProfile &ModelGet() { return *curr; }
void ModelSet(HwModel m) {
  for (const ModelProfile &p : kProfiles)
    if (p.id == m) {
      curr = &p;
      return;
    }
}

bool ModelParse(const std::string &name, HwModel &out) {
  for (const ModelProfile &p : kProfiles)
    if (name == p.name) { out = p.id; return true; }
  return false;
}


const char *ModelNames(){return "dmg0, dmg, mgb, sgb, sgb2, cgb0, cgb";}
