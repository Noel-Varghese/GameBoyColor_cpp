#include "SaveState.h"
#include "CRC32.h"
#include "StateStream.h"
#include "../APU/APU.h"
#include "../CPU/CPU.h"
#include "../Cartridge/Cartridge.h"
#include "../HEART/heart.h"
#include "../JOYPAD/JOYPAD.h"
#include "../Log/logger.h"
#include "../MODEL/Model.h"
#include "../Memory/MemoryBus.h"
#include "../PPU/PPU.h"
#include "../TIMER/timer.h"
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace savestate {
namespace {
  const char kMagic[8] = {'G', 'B', 'C', 'S', 'T', 'A', 'T', 'E'};
constexpr size_t kMaxFileSize = 8u * 1024 * 1024; // the largest real state (MBC6) is about 1.3 MB
constexpr size_t kCrcSize = 4;

  void machine(StateStream &s, Cartridge &cart) {
  s.section("CPU ");
  CPU_state(s);
  s.section("MEM ");
  MemoryBus_state(s);
  s.section("TIMR");
  Timer_state(s);
  s.section("JOYP");
  Joypad_state(s);
  s.section("PPU ");
  PPU_state(s);
  s.section("APU ");
  APU_state(s);
  s.section("CART");
  cart.state(s);
  s.section("CORE");
  core_state(s);
  }

  struct Header {
    uint32_t ver = kFormatVersion;
    int64_t time = 0;
    uint32_t romCRC = 0;
    uint32_t romSize = 0;
    uint8_t model = 0;
    bool CGB_Mode = false;
    std::string title;
  };

  void headerBody(StateStream &s, Header &h) {
  s.io(h.time);
  s.io(h.romCRC);
  s.io(h.romSize);
  s.io(h.model);
  s.io(h.CGB_Mode);
  uint8_t length = static_cast<uint8_t>(h.title.size());
  s.io(length);
  if (s.loading())
    h.title.resize(length);
  if (length)
    s.raw(&h.title[0], length);
  }

  Header currentHeader(Cartridge &cart, const std::string &romPath) {
  Header h;
  h.time = static_cast<int64_t>(std::time(nullptr));
  h.romCRC = cart.RomCRC();
  h.romSize = static_cast<uint32_t>(cart.RomSize());
  h.model = static_cast<uint8_t>(ModelGet().id);
  h.CGB_Mode = MemoryBusCGB_Mode();
  h.title = cart.GameTitle();
  if (h.title.empty())
    h.title = fs::path(romPath).stem().string().substr(0, 64);
  return h;
  }

  struct Parsed {
    SlotInfo info;
    std::vector<uint8_t> snapshot;
  };
    
  Parsed problem(Parsed p, SlotStatus status, const std::string &why) {
    p.info.status = status;
    p.info.problem = why;
    return p;
  }

  Parsed parse(Cartridge &cart, const std::string &romPath, int slot) {
    Parsed p;
    p.info.slot = slot;
    const std::string path = slotPath(romPath, slot);
    std::error_code ec;
    if (!fs::exists(path, ec))
      return p;
    const auto size = fs::file_size(path, ec);
    if (ec)
      return problem(p, SlotStatus::Damaged, "The file cannot be read.");
    if (size < sizeof(kMagic) + sizeof(uint32_t) + kCrcSize || size > kMaxFileSize)
      return problem(p, SlotStatus::Damaged, "The file size is not that of a save state.");

    std::vector<uint8_t> file(static_cast<size_t>(size));
    std::ifstream in(path, std::ios::binary);
    if (!in.read(reinterpret_cast<char *>(file.data()), static_cast<std::streamsize>(size)))
      return problem(p, SlotStatus::Damaged, "The file cannot be read.");
    if (std::memcmp(file.data(), kMagic, sizeof(kMagic)) != 0)
      return problem(p, SlotStatus::Damaged, "This is not a save state file.");

    uint32_t stored = 0;
    for (size_t i = 0; i < kCrcSize; i++)
      stored |= static_cast<uint32_t>(file[file.size() - kCrcSize + i]) << (8 * i);
    file.resize(file.size() - kCrcSize);
    if (crc32_of(file.data(), file.size()) != stored)
      return problem(p, SlotStatus::Damaged, "Checksum mismatch: the file is incomplete or altered.");

    StateStream s(file);
    char magic[sizeof(kMagic)];
    s.raw(magic, sizeof(magic));
    Header h;
    s.io(h.ver);
    if (h.ver != kFormatVersion)
      return problem(p, SlotStatus::Incompatible, "Made by a different version of the emulator.");
    headerBody(s, h);
    std::vector<uint8_t> rgb(static_cast<size_t>(kThumbW) * kThumbH * 3);
    s.raw(rgb.data(), rgb.size());
    uint32_t length = 0;
    s.io(length);
    if (!s.ok() || length > file.size())
      return problem(p, SlotStatus::Damaged, "The file header is invalid.");
    p.snapshot.resize(length);
    s.raw(p.snapshot.data(), length);
    if (!s.ok() || !s.atEnd())
      return problem(p, SlotStatus::Damaged, "The saved data is cut short.");

    p.info.title = h.title;
    p.info.time = h.time;
    p.info.thumbnail.resize(static_cast<size_t>(kThumbW) * kThumbH);
    for (size_t i = 0; i < p.info.thumbnail.size(); i++)
      p.info.thumbnail[i] = 0xFF000000u | (static_cast<uint32_t>(rgb[i * 3]) << 16) |
	(static_cast<uint32_t>(rgb[i * 3 + 1]) << 8) | rgb[i * 3 + 2];

    if (h.romCRC != cart.RomCRC() || h.romSize != cart.RomSize())
      return problem(p, SlotStatus::Incompatible, "Belongs to a different game or ROM version.");
    if (h.model != static_cast<uint8_t>(ModelGet().id) || h.CGB_Mode != MemoryBusCGB_Mode())
      return problem(p, SlotStatus::Incompatible, "Saved while running as a different console model.");
    p.info.status = SlotStatus::Ready;
    return p;
  }

  bool keepCurrSave(Cartridge &cart) {
    if (!cart.has_battery())
      return true;
    if (!cart.sav_ram())
      return false;
    std::error_code ec;
    if (!fs::exists(cart.SavePath(), ec))
      return true;
    fs::copy_file(cart.SavePath(), cart.SavePath() + ".before-load", fs::copy_options::overwrite_existing, ec);
    return !ec;
  }

  } // namespace

  std::vector<uint8_t> capture(Cartridge &cart, size_t sizeHint) {
    StateStream s;
    s.reserve(sizeHint);
    machine(s, cart);
    return s.take();
  }

  bool restore(Cartridge &cart, const std::vector<uint8_t> &snapshot) {
    const std::vector<uint8_t> before = capture(cart, snapshot.size());
    StateStream in(snapshot);
    machine(in, cart);
    if (in.ok() && in.atEnd())
      return true;
    StateStream undo(before);
    machine(undo, cart);
    return false;
  }

  std::string slotPath(const std::string &romPath, int slot) {
    return fs::path(romPath).replace_extension(".ss" + std::to_string(slot)).string();
  }

  SlotInfo inspect(Cartridge &cart, const std::string &romPth, int slot) {
    return parse(cart, romPth, slot).info;
  }
  
  bool save(Cartridge &cart, const std::string &romPath, int slot, const uint32_t *frame, std::string &error) {
    StateStream s;
    char magic[sizeof(kMagic)];
    std::memcpy(magic, kMagic, sizeof(kMagic));
    s.raw(magic, sizeof(magic));
    Header h = currentHeader(cart, romPath);
    s.io(h.ver);
    headerBody(s, h);
    std::vector<uint8_t> rgb;
    rgb.reserve(static_cast<size_t>(kThumbW) * kThumbH * 3);
    for (int i = 0; i < kThumbW * kThumbH; i++) {
      rgb.push_back(static_cast<uint8_t>(frame[i] >> 16));
      rgb.push_back(static_cast<uint8_t>(frame[i] >> 8));
      rgb.push_back(static_cast<uint8_t>(frame[i]));
    }
    s.raw(rgb.data(), rgb.size());
    std::vector<uint8_t> snapshot = capture(cart);
    uint32_t length = static_cast<uint32_t>(snapshot.size());
    s.io(length);
    s.raw(snapshot.data(), snapshot.size());
    std::vector<uint8_t> file = s.take();
    const uint32_t crc = crc32_of(file.data(), file.size());
    for (size_t i = 0; i < kCrcSize; i++)
      file.push_back(static_cast<uint8_t>(crc >> (8 * i)));

    const std::string path = slotPath(romPath, slot), temp = path + ".tmp";
    bool written = false;
    {
      std::ofstream out(temp, std::ios::binary | std::ios::trunc);
      out.write(reinterpret_cast<const char *>(file.data()), static_cast<std::streamsize>(file.size()));
      out.close();
      written = !out.fail();
    }
    std::error_code ec;
    if (written)
      fs::rename(temp, path, ec);
    if (!written || ec) {
      error = ec ? ec.message() : "the file could not be written";
      fs::remove(temp, ec);
      Log_WARN("save state: " + error + " (" + path + ")");
      return false;
    }
    Log_INFO("save state written: " + path);
    return true;
  }

  bool load(Cartridge &cart, const std::string &romPath, int slot, std::string &error) {
    const Parsed p = parse(cart, romPath, slot);
    if (p.info.status != SlotStatus::Ready) {
      error = p.info.status == SlotStatus::Empty ? "The slot is empty." : p.info.problem;
      return false;
    }
    if (!keepCurrSave(cart)) {
      error = "Could not back up the current in-game save, so nothing was loaded.";
      return false;
    }
    if (!restore(cart, p.snapshot)) {
      error = "The saved data does not fit this game.";
      return false;
    }
    APU_Discard();
    Log_INFO("save state loaded: " + slotPath(romPath, slot));
    return true;
  }

  bool erase(const std::string &romPath, int slot, std::string &error) {
    std::error_code ec;
    fs::remove(slotPath(romPath, slot), ec);
    if (ec)
      error = ec.message();
    return !ec;
  }
  } // namespace savestate

