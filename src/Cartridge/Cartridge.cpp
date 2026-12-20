#include "../Log/logger.h"
#include "Cartridge.h"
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
  return type == NO_MBC || type == MBC1 || type == MBC2 || type == MBC3 || type == MBC5;
}


static const uint8_t kNintendoLogo[48] = { //Nintendo logo
  0xCE,0xED,0x66,0x66,0xCC,0x0D,0x00,0x0B,0x03,0x73,0x00,0x83,0x00,0x0C,0x00,0x0D,
  0x00,0x08,0x11,0x1F,0x88,0x89,0x00,0x0E,0xDC,0xCC,0x6E,0xE6,0xDD,0xDD,0xD9,0x99,
  0xBB,0xBB,0x67,0x63,0x6E,0x0E,0xEC,0xCC,0xDD,0xDC,0x99,0x9F,0xBB,0xB9,0x33,0x3E
};

bool Cartridge::load(const char* path){
  loaded = false;
  rom.clear();
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if(!file){
    Log_ERROR("COULD NOT OPEN THE FILE");
    return false;
  }
  std::streamsize size = file.tellg();
  if(size < 0x150 || size > MAX_CART_SIZE){
    Log_ERROR("INVALID ROM SIZE");
    return false;
  }
  std::vector<uint8_t> data((size_t)size);
  file.seekg(0, std::ios::beg);
  if(!file.read(reinterpret_cast<char*>(data.data()), size)){
    Log_ERROR("FAILED TO LOAD ROM");
    rom.clear();
    return false;
  }

  cartridge_type_info NewInfo = cart_type_data[data[0x0147]];//points to the Cartridge type

  if (!mapperSupported(NewInfo.type)) {
    char msg[96];
    snprintf(msg, sizeof(msg), "unspported cartridge type %02X (%s)",
             data[0x0142], NewInfo.readable_name);
    Log_ERROR(std::string(msg) +
              ": only ROM only, MBC1, MBC2, MBC3 and MBC5 are implemented");
    return false;
  }

  if (std::memcmp(&data[0x0104], kNintendoLogo, sizeof(kNintendoLogo)) != 0)
    Log_WARN(
        "Nintendo logo in the header does not match (homebrew or damaged ROM)");
  uint32_t fileBank =
      std::max<uint32_t>(2, (uint32_t)((data.size() + 0x3FFF) / 0x4000));
  uint32_t NewRomBanks;
  uint32_t declared = BanksFromROM_code(data[0x148]);
  if (declared != 0) {
    NewRomBanks = declared;
    if (data[0x0148] >= 0x52)
      Log_WARN("ROM size code " + std::to_string((int)data[0x0148]) +
               " is not used by licensed cartridges");
    if (declared != fileBank)
      Log_WARN("header says " + std::to_string(declared * 16) +
               " KiB of ROM but the file holds " +
               std::to_string(fileBank * 16) + " KiB");
  } else {
    NewRomBanks = fileBank;
    Log_WARN("unknown ROM size code in the header, using the file size instead");
  }
  size_t RAMbytes = 0;
  if (NewInfo.type == MBC2) {
    RAMbytes = 512;
  } else {
    uint8_t code = data[0x0149];
    bool valid = code <= 0x05;
    RAMbytes = valid ? RAMBytesFromCode(code) : 0;
    if (code == 0)
      Log_WARN("RAM size code 0x00 is not used by licensed cartridges, treating");
    if (!valid)
      Log_WARN("unknown RAM size code in the header");
    if (NewInfo.has_ram && RAMbytes == 0) {
      RAMbytes = 0;
      Log_WARN("size code lists RAM but the cartridge type has none, ignoring the RAM");
    }
  }
  if (loaded && info.has_battery && (DirtyRam || NewInfo.has_timer)) {
    if (!sav_ram()) {
      Log_ERROR("could not save the current cartridge, keeping it instead of "
                "loading " +
                std::string(path));
      return false;
    }
  }
  rom.swap(data); // new cartridge replaces the old one
  info = NewInfo;
  romBanks = NewRomBanks;
  RomBankMask = pow2_cell(romBanks) - 1;
  ram.assign(RAMbytes, 0);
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
  rtc = RTC();
  rtc.last_update = (int64_t)clock_fn();
  std::memset(rtc_latched, 0, sizeof(rtc_latched));
  save_path = path;
  size_t dot = save_path.find_last_of('.');
  size_t slash = save_path.find_last_of("/\\");
  if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
    save_path.resize(dot);
  save_path += ".sav";
  loaded = true;
  Log_INFO("ROM loaded: " + std::string(path) + " ( " +
           std::to_string((long long)size) + " bytes )");
  if (!SavesDisabled && info.has_battery && (!ram.empty() || info.has_timer))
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

  snprintf(buff, sizeof(buff), "ROM banks: %u, RAM: %u bytes", RomBank, (unsigned)ram.size());
  
  uint8_t sum=0;
  for(int i = 0x0134;i <= 0x014C;i++) sum = sum - rom[i] - 1;
  if(sum != Checksum()) Log_WARN("HEADER CHECKSUM DOES NOT MATCH, THIS ROM MAY BE CORRUPT");
}

// MBC bank switching
void Cartridge::write(uint16_t addr, uint8_t val){
  if (addr >= 0x8000)
    return;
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
      RomBank = val & 0x7F;
      if(RomBank == 0) RomBank = 1;
    } else if (addr < 0x6000)
      RamBank = val;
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
    else if(addr < 0x6000) RamBank = info.has_rumble ? (val & 0x07) : (val & 0x0F);
    break;
  default:break;
  }
}//MBC bank switching


uint8_t Cartridge::read(uint16_t address) const{
  if(address >= 0x8000) return 0xFF;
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
  else if (info.type == MBC3 && bank > 3)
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
  if (info.type == MBC2) {
    if (!RamEnabled || ram.empty())
      return 0xFF;
    return (uint8_t)(ram[address & 0x1FF] | 0xF0);
  }
  if (!RamEnabled && info.type != NO_MBC)
    return 0xFF;
  if (info.type == MBC3 && RamBank >= 0x08 && RamBank <= 0x0C) {
    return info.has_timer ? RTC_read(RamBank) : 0xFF;
  }
  size_t idx;
  return RAM_idx(address, idx) ? ram[idx] : 0xFF;
}

void Cartridge::write_ram(uint16_t address, uint8_t value){
  if (address < 0xA000 || address > 0xBFFF)
    return;
  if (info.type == MBC2) {
    if (!RamEnabled || ram.empty())
      return;
    ram[address & 0x1FF] = (uint8_t)(value & 0x0F);
    DirtyRam = true;
    return;
  }
  if (!RamEnabled && info.type != NO_MBC)
    return;
  if (info.type == MBC3 && RamBank >= 0x08 && RamBank <= 0x0C) {
    if (info.has_timer)
      RTC_write(RamBank, value);
    return;
  }
  size_t idx;
  if (RAM_idx(address, idx)) {
    ram[idx] = value;
    DirtyRam = true;
  }
}


// MBC real time clock

uint64_t Cartridge::RTC_Total() const {
  if (rtc.halt)
    return rtc.sec;
  int64_t now = (int64_t)clock_fn();
  int64_t elapse = now - rtc.last_update;
  return rtc.sec + (elapse > 0 ? (uint64_t)elapse : 0);
}

void Cartridge::RTC_latch() {
  uint64_t total = RTC_Total();
  uint64_t days = total / 86400;
  bool carry = rtc.carry || days >= 512;
  rtc_latched[0] = (uint8_t)(total % 60);
  rtc_latched[1] = (uint8_t)((total / 60) % 60);
  rtc_latched[2] = (uint8_t)((total / 3600) % 24);
  rtc_latched[3] = (uint8_t)(days & 0xFF);
  rtc_latched[4] = (uint8_t)(((days >> 8) & 0x01) | (rtc.halt ? 0x40 : 0) |
                             (carry ? 0x80 : 0));
  if (days >= 512)
    rtc.carry = true;
}

uint8_t Cartridge::RTC_read(uint8_t reg) const {
  return rtc_latched[reg - 0x08];
}

void Cartridge::RTC_write(uint8_t reg, uint8_t val) {
  uint64_t total = RTC_Total();
  uint64_t days = total / 86400;
  uint64_t sec = total % 60;
  uint64_t min = (total / 60) % 60;
  uint64_t hrs = (total / 3600) % 24;
  switch (reg) {
  case 0x08:
    sec = val % 60;
    break;
  case 0x09:
    min = val % 60;
    break;
  case 0x0A:
    hrs = val % 24;
    break;
  case 0x0B:
    days = (days & 0x100) | val;
    break;
  case 0x0C:
    days = (days & 0xFF) | ((uint64_t)(val & 0x01) << 8);
    rtc.carry = (val & 0x80) != 0;
    if (val & 0x40)
      rtc.halt = true;
    else if (rtc.halt)
      rtc.halt = false;
    break;
  default:return;
  }
  rtc.sec = days * 86400 + hrs * 3600 + min * 60 + sec;
  rtc.last_update = (int64_t)clock_fn();
  DirtyRam = true;
}

void Cartridge::load_sav() {
  std::ifstream f(save_path, std::ios::binary | std::ios::ate);
  if (!f)
    return;
  std::streamsize size = f.tellg();
  f.seekg(0, std::ios::beg);
  if ((size_t)size < ram.size()) {
    Log_WARN("save file is smaller than the cartridge RAM, ignoring: " + save_path);
    return;
  }
  if (!ram.empty())
    f.read(reinterpret_cast<char *>(ram.data()), (std::streamsize)ram.size());
  if (info.has_timer && (size_t)size >= ram.size() + 17) {
    uint8_t foot[17];
    f.read(reinterpret_cast<char *>(foot), 17);
    uint64_t seconds = 0, stamp = 0;
    for (int i = 0; i < 8; i++) {
      seconds |= (uint64_t)foot[i] << (8 * i);
      stamp |= (uint64_t)foot[8 + i] << (8 * i);
    }
    rtc.sec = seconds;
    rtc.last_update = (int64_t)stamp;
    rtc.halt = (foot[16] & 0x01) != 0;
    rtc.carry = (foot[16] & 0x02) != 0;
  }
  Log_INFO("loaded save: " + save_path);
}

bool Cartridge::sav_ram() {
  if (SavesDisabled || !loaded || !info.has_battery || (ram.empty() && !info.has_timer))
    return true;
  std::string temp = save_path + ".tmp";
  bool ok;
  {
    std::ofstream f(temp, std::ios::binary | std::ios::trunc);
    ok = f.good();
    if (ok && !ram.empty()) {
      f.write(reinterpret_cast<const char *>(ram.data()),
              (std::streamsize)ram.size());
      ok = f.good();
    }
    if (ok && info.has_timer) {
      uint8_t foot[17];
      uint64_t sec = rtc.sec, stamp = (uint64_t)rtc.last_update;
      for (int i = 0; i < 8; i++) {
        foot[i] = (uint8_t)(sec >> (8 * i));
        foot[8 + i] = (uint8_t)(stamp >> (8 * i)); }
      foot[16] = (uint8_t)((rtc.halt ? 1 : 0) | (rtc.carry ? 2 : 0));
      f.write(reinterpret_cast<const char*>(foot), 17);
      ok = f.good();
    }
    if (ok) {
      f.flush();
      ok = f.good();
    }
    f.close();
    if(f.fail())ok = false;
    }
    if (ok && std::rename(temp.c_str(), save_path.c_str()) != 0)
      ok = false;
    if (!ok) {
      std::remove(temp.c_str());
      return false;
    }
    DirtyRam = false;
    return true;
}

Cartridge::~Cartridge() {
  if (!SavesDisabled && loaded && info.has_battery && (DirtyRam || info.has_timer)) {
    if (!sav_ram())
      std::fprintf(stderr, "could not write the save file %s\n", save_path.c_str()); 
  }
}
