#include "../Log/logger.h"
#include <filesystem>
#include <mutex>
#include <set>
#include "Cartridge.h"
#include "../ARCHIVE/Archive.h"
#include "../STATE/CRC32.h"
#include "../STATE/StateStream.h"
#include <ctime>
#include <ios>
#include <iostream>
#include <fstream>
#include <string>
#include <cstring>
#include <cstdio>
#include <algorithm>


static time_t host_clock() { return std::time(nullptr); }
static time_t (*clock_fn)() = host_clock;

void Cartridge::set_clock(time_t (*fn)()) { clock_fn = fn ? fn : host_clock; }
static uint32_t pow2_cell(uint32_t v) {
  uint32_t p = 1;
  while (p < v)
    p <<= 1;
  return p;
}

static uint32_t BanksFromROM_code(uint8_t code) {
  if (code <= 0x08)
    return 2u << code;
  switch (code) {
  case 0x52:
    return 72;
  case 0x53:
    return 80;
  case 0x54:
    return 96;
  default:
    return 0;
  }
}

static size_t RAMBytesFromCode(uint8_t code) {
  switch (code) {
  case 0x01:
    return 0x0800;
  case 0x02:
    return 0x2000;
  case 0x03:
    return 0x8000;
  case 0x04:
    return 0x20000;
  case 0x05:
    return 0x10000;
  default:return 0;
  }
}

static bool mapperSupported(CART_TYPE type) {
  return type != POCKET_CAMERA && type != UNUSED;
}

static uint64_t host_now() {
  time_t t = clock_fn();
  return t > 0 ? (uint64_t)t:0;
}

static bool WriteFileAtomic(const std::string &path,
                            const std::vector<uint8_t> &bytes) {
  std::string temp = path + ".tmp";
  bool ok;
  {
    std::ofstream f(temp, std::ios::binary | std::ios::trunc);
    ok = f.good();
    if (ok && !bytes.empty()) {
      f.write(reinterpret_cast<const char *>(bytes.data()),
              (std::streamsize)bytes.size());
      ok=f.good();
    }
    if (ok) {
      f.flush();
      ok = f.good();
    }
    f.close();
    if (f.fail())
      ok = false;
  }
  if (ok) {
    std::error_code ec;
    std::filesystem::rename(temp, path, ec);
    ok = !ec;
  }
  if (!ok)
    std::remove(temp.c_str());
  return ok;
}

static const uint8_t kNintendoLogo[48] = { //Nintendo logo
  0xCE,0xED,0x66,0x66,0xCC,0x0D,0x00,0x0B,0x03,0x73,0x00,0x83,0x00,0x0C,0x00,0x0D,
  0x00,0x08,0x11,0x1F,0x88,0x89,0x00,0x0E,0xDC,0xCC,0x6E,0xE6,0xDD,0xDD,0xD9,0x99,
  0xBB,0xBB,0x67,0x63,0x6E,0x0E,0xEC,0xCC,0xDD,0xDC,0x99,0x9F,0xBB,0xB9,0x33,0x3E
};

bool Cartridge::load(const char* path, const std::string &save_override){
  std::vector<uint8_t> data;
  if (archive::is_archive(path)) {
    std::string why;
    if (!archive::extract(path, data, why)) {
      Log_ERROR("COULD NOT OPEN THE ARCHIVE: " + why);
      return false;
    }
  } else {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
      Log_ERROR("COULD NOT OPEN THE FILE");
      return false;
    }
    std::streamsize size = file.tellg();
    if(size < 0x150 || size > MAX_CART_SIZE){
      Log_ERROR("INVALID ROM SIZE");
      return false;
    }
    data.resize((size_t)size);
    file.seekg(0, std::ios::beg);
    if(!file.read(reinterpret_cast<char*>(data.data()), size)){
      Log_ERROR("FAILED TO LOAD ROM");
      return false;
    }
  }
  std::string sav = path;
  size_t dot = sav.find_last_of('.');
  size_t slash = sav.find_last_of("/\\");
  if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
    sav.resize(dot);
  sav += ".sav";
  if (!save_override.empty())
    sav = save_override;
  const size_t rom_bytes = data.size();
  if (!load_img(std::move(data), sav))
    return false;
  Log_INFO("ROM loaded: " + std::string(path) + " ( " + std::to_string((unsigned long long)rom_bytes) + " bytes )");
  return true;
}

bool Cartridge::claimSave(const std::string &path, bool wanted) {
  static std::mutex lock;
  static auto *inUse = new std::set<std::string>;
  std::string key;
  if (wanted && !path.empty()) {
    std::error_code ec;
    key = std::filesystem::weakly_canonical(path, ec).string();
    if (ec || key.empty())
      key = path;
  }
  std::lock_guard<std::mutex> guard(lock);
  if (key != claimed_save && !key.empty() && inUse->count(key))
    return false;
  if (!claimed_save.empty())
    inUse->erase(claimed_save);
  if (!key.empty())
    inUse->insert(key);
  claimed_save = key;
  return true;
}

bool Cartridge::load_img(std::vector<uint8_t> &&data,
                         const std::string &sav_file) {
  if (data.size() < 0x150 || data.size() > (size_t)MAX_CART_SIZE) {
    Log_ERROR("INVALID ROM SIZE");
    return false;
  }
  size_t hb = 0;
  if (data.size() >= 0x8000) {
    size_t cand = data.size() - 0x8000;
    uint8_t t = data[cand + 0x0147];
    if ((t == 0x0B || t == 0x0C || t == 0x0D) &&
        std::memcmp(&data[cand + 0x0104], kNintendoLogo,
                    sizeof(kNintendoLogo)) == 0)
      hb = cand;
    else if (data.size() > 0x8000 && (data[0x0147] == 0x0B || data[0x0147] == 0x0C || data[0x0147] == 0x0D) && std::memcmp(&data[0x0104], kNintendoLogo, sizeof(kNintendoLogo)) == 0) {
      std::rotate(data.begin(), data.begin() + 0x8000, data.end());
      hb = data.size() - 0x8000;
      Log_INFO("MMM01 dump with the menu stored first: restored the hardware ROM order");
    }
  }
  const uint8_t *h = data.data() + hb;
  cartridge_type_info NewInfo = cart_type_data[h[0x0147]];
  if (!mapperSupported(NewInfo.type)) {
    char msg[96];
    snprintf(msg, sizeof(msg), "unsupported cartridge type %02X (%s)",
             h[0x0147], NewInfo.readable_name);
    Log_ERROR(std::string(msg) + (NewInfo.type == POCKET_CAMERA
                  ? ": the Pocket Camera needs a camera sensor and is not implemented"
                  : ": not an assigned cartridge type"));
    return false;
  }
  if (std::memcmp(&h[0x0104], kNintendoLogo, sizeof(kNintendoLogo)) != 0)
    Log_WARN(
        "Nintendo logo in the header does not match (homebrew or damaged ROM)");
  if (NewInfo.type == MMM01 && hb == 0 && data.size() > 0x8000)
    Log_WARN("MMM01 header found at the start of the ROM, not in its last 32 KiB. The menu will not boot correctly");
  uint32_t filebank =
      std::max<uint32_t>(2, (uint32_t)((data.size() + 0x3FFF) / 0x4000));
  uint32_t NewRomBanks;
  uint32_t declared = BanksFromROM_code(h[0x148]);
  if (declared != 0) {
    NewRomBanks = declared;
    if(h[0x0148] >= 0x52)
      Log_WARN("ROM size code " + std::to_string((int)h[0x0148]) +
               " is not used by licensed cartridges");
    if(declared < filebank){
      NewRomBanks = filebank;
      Log_WARN("header says " + std::to_string(declared * 16) +
               " KiB of ROM but the file holds " + std::to_string(filebank * 16) +
               " KiB, using the file size");
    } else if (declared > filebank) {
      Log_WARN("header says " + std::to_string(declared * 16) +
               " KiB of ROM but the file holds " +
               std::to_string(filebank * 16) + " KiB, the missing banks read as 0xFF");
    }
  } else {
    NewRomBanks = filebank;
    Log_WARN("unknown ROM size code in the header, using the file size instead");
  }
  size_t RAMbytes = 0;
  switch (NewInfo.type) {
  case MBC2:
    RAMbytes = 512;
    break;
  case MBC7:
    RAMbytes = 256; 
    break;
  case MBC6:
    RAMbytes = 0x8000; 
    break;
  case BANDAI_TAMA5:
    RAMbytes = 32;
    break;
  default: {
    uint8_t code = h[0x0149];
    bool valid = code <= 0x05;
    RAMbytes = valid ? RAMBytesFromCode(code) : 0;
    if (!valid)
      Log_WARN("unknown RAM size code in the header");
    if (NewInfo.has_ram && RAMbytes == 0)
      Log_WARN("cartridge type lists RAM but the header RAM size is 0, no RAM is mapped");
    if (!NewInfo.has_ram && RAMbytes != 0)
      Log_WARN("header lists RAM but the cartridge type has none, mapping the RAM anyway");
    break;
  }
  }
  if (wants_save()) {
    if (!sav_ram()) {
      Log_ERROR("could not save the current cartridge, keeping it instead of "
                "loading the new one");
      return false;
    }
  }
  if (!claimSave(sav_file, NewInfo.has_battery && !SavesDisabled)) {
    Log_ERROR("this save file is already used by another console: " + sav_file);
    return false;
  }
  rom.swap(data);
  rom_crc = crc32_of(rom.data(), rom.size());
  loaded = false;
  info = NewInfo;
  header_base = hb;
  romBanks = NewRomBanks;
  RomBankMask = pow2_cell(romBanks) - 1;
  mbc3_30 = info.type == MBC3 && (romBanks > 128 || RAMbytes > 0x8000);
  mapper.reset();
  ram.clear();
  MapperConfig mc;
  mc.rom = &rom;
  mc.rom_banks = romBanks;
  mc.ram_bytes = RAMbytes;
  switch (info.type) {
  case MMM01: mapper = make_mmm01(mc); break;
  case HuC1: mapper = make_huc1(mc); break;
  case HuC3: mapper = make_huc3(mc); break;
  case MBC6: mapper = make_mbc6(mc); break;
  case MBC7: mapper = make_mbc7(mc); break;
  case BANDAI_TAMA5: mapper = make_tama5(mc); break;
  default: break;
  }
  if (!mapper)
    ram.assign(RAMbytes, 0);
  ramTotal = mapper ? mapper->RamSize() : RAMbytes;
  ramBanks = RAMbytes ? (uint32_t)((RAMbytes + 0x1FFF) / 0x2000) : 0;
  RamBankMask = ramBanks ? pow2_cell(ramBanks) - 1 : 0;
  RomBank = 1;
  MBC1_lo = 1;
  MBC1_hi = 0;
  MBC1_mode = false;
  MBC1_multicart = false;
  if (info.type == MBC1 && rom.size() == 0x100000) {
    int logo = 0;
    for (size_t b : {0x10u, 0x20u, 0x30u}) {
      size_t off = b * 0x4000 + 0x104;
      if (std::equal(rom.begin() + 0x104, rom.begin() + 0x134,
                     rom.begin() + off))
        logo++;
    }
    MBC1_multicart = logo >= 2;
    if (MBC1_multicart)
      Log_INFO("MBC1 multicart (MBC1M) detected");
  }
   RamBank = 0;
  RamEnabled = false;
  DirtyRam = false;
  latchPrev = 0xFF;
  RumbleOn = false;
  rtc.reset();
  has_clock = (info.type == MBC3 && info.has_timer) || info.type == HuC3 || info.type == BANDAI_TAMA5;
  save_path = sav_file;
  loaded = true;
  if (mapper)
    Log_INFO(std::string("mapper: ") + mapper->name());
  else if (info.type == MBC3 && mbc3_30)
    Log_INFO("mapper: MBC30");
  if (!SavesDisabled && !save_path.empty() && info.has_battery &&
      (mapper || !ram.empty() || info.has_timer))
    load_sav();
  return true;
}

void Cartridge::print_info(){
  if(!loaded){
    Log_WARN("NO ROM LOADED");
    return;
  }

  std::vector<uint8_t> t = Title();
  std::string title(t.begin(), t.end());
  title.resize(strlen(title.c_str()));

  char buff[64];
  Log_INFO("Title: "+title);
  snprintf(buff, sizeof(buff), "Type: %02X (%s)", Cartridge_Type(), info.readable_name);
  Log_INFO(std::string(buff));
  
  snprintf(buff, sizeof(buff), "CGB flag: %02X", CGB_Flag());
  Log_INFO(std::string(buff));

  snprintf(buff, sizeof(buff), "SGB Flag: %02X", SGB_Flag());
  Log_INFO(std::string(buff));

snprintf(buff, sizeof(buff), "ROM Size: %02X", ROM_Size());
  Log_INFO(std::string(buff));

snprintf(buff, sizeof(buff), "RAM Size: %02X", RAM_Size());
  Log_INFO(std::string(buff));

  snprintf(buff, sizeof(buff), "Destination: %02X", Destination_code());
  Log_INFO(std::string(buff));

  snprintf(buff, sizeof(buff), "Version: %02X", Mask_Rom_Version());
  Log_INFO(std::string(buff));

  snprintf(buff, sizeof(buff), "Checksum: %02X", Checksum());
  Log_INFO(std::string(buff));

  snprintf(buff, sizeof(buff), "Global_Checksum: %04X", Global_Checksum());
  Log_INFO(std::string(buff));

  snprintf(buff, sizeof(buff), "ROM banks: %u, RAM: %u bytes", romBanks,
           (unsigned)ramTotal);
  Log_INFO(std::string(buff));
  
  uint8_t sum=0;
  for (int i = 0x0134; i <= 0x014C; i++)
    sum = sum - hdr(i) - 1;
  if(sum != Checksum()) Log_WARN("HEADER CHECKSUM DOES NOT MATCH, THIS ROM MAY BE CORRUPT");
}

// MBC bank switching
void Cartridge::write(uint16_t addr, uint8_t val){
  if (addr >= 0x8000)
    return;
  if (mapper) {
    mapper->writeReg(addr, val);
    return;
  }
  switch (info.type) {
  case MBC1:
    if (addr < 0x2000)
      RamEnabled = (val & 0x0F) == 0x0A;
    else if (addr < 0x4000) {
      MBC1_lo = val & 0x1F;
      if(MBC1_lo == 0) MBC1_lo = 1;
    } else if (addr < 0x6000)
      MBC1_hi = val & 0x03;
    else MBC1_mode = (val & 0x01)!=0;
    break;
  case MBC2:
    if (addr < 0x4000) {
      if (addr & 0x0100) {
        RomBank = val & 0x0F;
	if(RomBank == 0)RomBank = 1;
      } else {
	RamEnabled = (val & 0x0F) == 0x0A;
      }
    }
    break;
  case MBC3:
    if (addr < 0x2000)
      RamEnabled = (val & 0x0F) == 0x0A;
    else if (addr < 0x4000) {
      RomBank = val & (mbc3_30 ? 0xFF : 0x7F);
      if(RomBank == 0) RomBank = 1;
    } else if (addr < 0x6000)
      RamBank = val & 0x0F;
    else {
      if (latchPrev == 0x00 && val == 0x01)
        RTC_latch();
      latchPrev = val;
    }
    break;
  case MBC5:
    if(addr < 0x2000) RamEnabled = (val & 0x0F) == 0x0A;
    else if(addr < 0x3000) RomBank = (uint16_t)((RomBank & 0x100) | val);
    else if(addr < 0x4000) RomBank = (uint16_t)((RomBank & 0x0FF) | ((val & 0x01) << 8));
    else if (addr < 0x6000) {
      RamBank = info.has_rumble ? (val & 0x07) : (val & 0x0F);
      if (info.has_rumble) { 
        bool r = (val & 0x08) != 0;
        if (r != RumbleOn) {
          RumbleOn = r;
          if (rumble_cb)
            rumble_cb(r);
        }
      }
    }
    break;
  default:break;
  }
}//MBC bank switching


uint8_t Cartridge::read(uint16_t address) const{
  if (address >= 0x8000)
    return 0xFF;
  if(mapper)return mapper->readRom(address);
  uint32_t bank;
  if (address < 0x4000) {
    bank = 0;
    if(info.type == MBC1 && MBC1_mode) bank = ((uint32_t)MBC1_hi << (MBC1_multicart ? 4 : 5)) & RomBankMask;
  } else {
    switch (info.type) {
    case MBC1:
      bank = (((uint32_t)MBC1_hi << (MBC1_multicart ? 4 : 5)) | (MBC1_multicart ? (MBC1_lo & 0x0Fu) : MBC1_lo)) & RomBankMask;
      break;
    case MBC2:
    case MBC3:
    case MBC5:
      bank = RomBank & RomBankMask;
      break;
    default: bank = 1;break;
    }
  }
  size_t off = (size_t)bank * 0x4000 + (address & 0x3FFF);
  return off < rom.size() ? rom[off] : 0xFF;
}

bool Cartridge::RAM_idx(uint16_t add, size_t& idx)const {
  if (ram.empty())
    return false;
  uint32_t bank = 0;
  if (info.type == MBC1)
    bank = MBC1_mode ? MBC1_hi : 0;
  else if (info.type == MBC3 || info.type == MBC5)
    bank = RamBank;
  if (info.type == MBC3 && !mbc3_30 && info.has_timer && bank > 3)
    return false;
  bank &= RamBankMask;
  size_t off = (size_t)bank * 0x2000 + (add - 0xA000);
  if (ram.size() < 0x2000)
    off = (add - 0xA000) % ram.size();
  if (off >= ram.size())
    return false;
  idx = off;
  return true;
}

uint8_t Cartridge::read_ram(uint16_t address) const{
  if (address < 0xA000 || address > 0xBFFF)
    return 0xFF;
  if(mapper)return mapper->readRam(address);
  if (info.type == MBC2) {
    if (!RamEnabled || ram.empty())
      return 0xFF;
    return (uint8_t)(ram[address & 0x1FF] | 0xF0);
  }
  if (!RamEnabled && info.type != NO_MBC)
    return 0xFF;
  if (info.type == MBC3 && (RamBank & 0x08)) {
    return (info.has_timer && RamBank <= 0x0C) ? RTC_read(RamBank) : 0xFF ;
  }
  size_t idx;
  return RAM_idx(address, idx) ? ram[idx] : 0xFF;
}

void Cartridge::write_ram(uint16_t address, uint8_t value){
  if (address < 0xA000 || address > 0xBFFF)
    return;
  RamBusy = true;
  if (mapper) {
    mapper->writeRam(address, value);
    return;
  }
  if (info.type == MBC2) {
    if (!RamEnabled || ram.empty())
      return;
    ram[address & 0x1FF] = (uint8_t)(value & 0x0F);
    DirtyRam = true;
    return;
  }
  if (!RamEnabled && info.type != NO_MBC)
    return;
  if (info.type == MBC3 && (RamBank & 0x08)) {
    if (info.has_timer && RamBank <= 0x0C)
      RTC_write(RamBank, value);
    return;
  }
  size_t idx;
  if (RAM_idx(address, idx)) {
    ram[idx] = value;
    DirtyRam = true;
  }
}

void Cartridge::cheat_ram(uint32_t bank, uint16_t add, uint8_t val) {
  if (add < 0xA000 || add > 0xBFFF) return;
  if (mapper) { mapper->cheatRam(bank, add, val); return; }
  if (ram.empty()) return;
  size_t idx;
  if (info.type == MBC2) {
    idx = add & 0x1FF;
    val &= 0x0F;
  } else {
    idx = ((size_t)(bank & RamBankMask) * 0x2000 + (add - 0xA000)) % ram.size();
  }
  if (ram[idx] != val) {
    ram[idx] = val;
    DirtyRam = true;
  }
}

// MBC real time clock
void Cartridge::RTC_latch() { rtc.latch(); }

uint8_t Cartridge::RTC_read(uint8_t reg) const{ return rtc.readLatched((uint8_t)(reg - 0x08));}

void Cartridge::RTC_write(uint8_t reg, uint8_t val) {
  rtc.write((uint8_t)(reg - 0x08), val);
  DirtyRam = true;
}

void Cartridge::tick_clk(uint32_t dots) {
  if (!loaded)
    return;
  if (mapper)
    mapper->tick(dots);
  else if (info.type == MBC3 && info.has_timer)
    rtc.tick(dots);
}

void Cartridge::state(StateStream &s) {
  s.io(RomBank);
  s.io(MBC1_lo);
  s.io(MBC1_hi);
  s.io(MBC1_mode);
  s.io(RamBank);
  s.io(RamEnabled);
  s.io(latchPrev);
  bool rumbling = RumbleOn;
  s.io(rumbling);
  rtc.state(s);
  s.io(ram);
  if (mapper)
    mapper->state(s);
  if (!s.loading() || !s.ok())
    return;
  if (rumbling != RumbleOn && rumble_cb)
    rumble_cb(rumbling);
  RumbleOn = rumbling;
  if (info.has_battery) {
    DirtyRam = true;
    if (mapper)
      mapper->markDirty();
  }
}

std::string Cartridge::GameTitle() const {
  std::string title;
  if (!loaded)
    return title;
  const size_t end = (hdr(0x143) & 0x80) ? 0x143 : 0x144; 
  for (size_t at = 0x134; at < end && hdr(at) != 0; at++)
    if (hdr(at) >= 0x20 && hdr(at) < 0x7F)
      title += (char)hdr(at);
  while (!title.empty() && title.back() == ' ')
    title.pop_back();
  return title;
}

const char *Cartridge::MapperName() const {
  if (!loaded)
    return "none";
  if (mapper)
    return mapper->name();
  switch (info.type) {
  case NO_MBC: return "ROM only";
  case MBC1: return MBC1_multicart ? "MBC1M" : "MBC1";
  case MBC2: return "MBC2";
  case MBC3: return mbc3_30 ? "MBC30" : "MBC3";
  case MBC5: return "MBC5";
  default:
    return "unknown";
  }
}

void Cartridge::load_sav() {
  std::ifstream f(save_path, std::ios::binary | std::ios::ate);
  if (!f)
    return;
  std::streamsize size = f.tellg();
  if (size < 0)
    return;
  f.seekg(0, std::ios::beg);
  std::vector<uint8_t> img((size_t)size);
  if (size > 0 && !f.read(reinterpret_cast<char *>(img.data()), size)) {
    Log_WARN("could not read the save file: " + save_path);
    return;
  }
  if (mapper) {
    if (!mapper->load_img(img, host_now())) {
      Log_WARN("save file is smaller than the cartridge RAM, ignoring: " + save_path);
      return;
    }
    Log_INFO("loaded save: " + save_path);
    return;
  }
  if (img.size() < ram.size()) {
    Log_WARN("save file is smaller than the cartridge RAM, ignoring: " + save_path);
    return;
  }
  std::copy(img.begin(), img.begin() + (std::ptrdiff_t)ram.size(), ram.begin());
  if (info.has_timer && img.size() > ram.size()) {
    if (!rtc.readFooter(img.data() + ram.size(), img.size() - ram.size(), host_now()))
      Log_WARN("unrecognised clock data in the save file (" + std::to_string(img.size() - ram.size()) +
               " bytes), the clock starts from zero");
  }
  Log_INFO("loaded save: " + save_path);
}

bool Cartridge::sav_ram() {
  if (SavesDisabled || !loaded || save_path.empty() || !info.has_battery ||
      (!mapper && ram.empty() && !info.has_timer))
    return true;
  std::vector<uint8_t> img;
  if (mapper) {
    img = mapper->sav_img(host_now());
  } else {
    img = ram;
    if (info.has_timer) {
      uint8_t foot[MBC3RTC::FOOTER_SIZE];
      rtc.writeFooter(foot, host_now());
      img.insert(img.end(), foot, foot + sizeof(foot));
    }
  }
  if (!WriteFileAtomic(save_path, img))
    return false;
  DirtyRam = false;
  if (mapper)
    mapper->clearDirty();
  return true;
}

void Cartridge::FlushSaves() {
  if (!hasUnsaved())
    return;
  if (!sav_ram())
    Log_WARN("could not write the save file " + save_path);
}

Cartridge::~Cartridge() {
  if (wants_save()) {
    if (!sav_ram())
      std::fprintf(stderr, "could not write the save file %s\n", save_path.c_str()); 
  }
  claimSave("", false);
}
