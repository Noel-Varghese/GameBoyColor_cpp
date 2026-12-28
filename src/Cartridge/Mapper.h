#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

class StateStream;

struct MapperConfig {
  const std::vector<uint8_t> *rom = nullptr;
  uint32_t rom_banks = 2;
  size_t ram_bytes = 0;
};

class Mapper {
public:
  explicit Mapper(const MapperConfig &c) : rom_(*c.rom), cfg_(c) {
    rom_mask_ = pow2_ceil(c.rom_banks) - 1;
  }
  virtual ~Mapper() = default;
  virtual const char *name() const = 0;
  virtual uint8_t readRom(uint16_t addr) const = 0;
  virtual void writeReg(uint16_t addr, uint8_t val) = 0;
  virtual uint8_t readRam(uint16_t addr) const = 0;
  virtual void writeRam(uint16_t addr, uint8_t v) = 0;
  virtual void cheatRam(uint32_t, uint16_t, uint8_t) {}

  virtual void tick(uint32_t dots) { (void)dots; }
  virtual void state(StateStream &s) = 0;
  virtual std::vector<uint8_t> sav_img(uint64_t HostNow) const = 0;
  virtual bool load_img(const std::vector<uint8_t> &img, uint64_t HostNow) = 0;
  virtual size_t RamSize() const { return cfg_.ram_bytes; }
  bool dirty() const { return dirty_; }
  void clearDirty() { dirty_ = false; }
  void markDirty() { dirty_ = true; }

  // optional peripherals
  
  virtual void set_tilt(float rght, float up) {
    (void)rght;
    (void)up;
  }
  virtual void set_ir_ip(bool light) { (void)light; }
  virtual bool ir_op() const { return false; }
  virtual void setToneCallback(void (*cb)(uint8_t)) { (void)cb; }

  static uint32_t pow2_ceil(uint32_t val) {
    uint32_t p = 1;
    while (p < val)
      p <<= 1;
    return p;
  }

protected:
  static bool restoreRam(std::vector<uint8_t> &ram,
                         const std::vector<uint8_t> &img, size_t offset = 0) {
    if (img.size() < offset + ram.size())
      return false;
    std::copy(img.begin() + (std::ptrdiff_t)offset,
              img.begin() + (std::ptrdiff_t)(offset + ram.size()), ram.begin());
    return true;
  }
  uint8_t romByte(size_t off) const {
    return off < rom_.size() ? rom_[off] : 0xFF;
  }
  uint8_t romBankByte(uint32_t bank16k, uint16_t off14) const {
    return romByte((size_t)(bank16k & rom_mask_) * 0x4000 + (off14 & 0x3FFF));
  }
  const std::vector<uint8_t> &rom_;
  MapperConfig cfg_;
  uint32_t rom_mask_ = 1;
  bool dirty_ = false;
};

std::unique_ptr<Mapper> make_mmm01(const MapperConfig &);
std::unique_ptr<Mapper> make_huc1(const MapperConfig &);
std::unique_ptr<Mapper> make_huc3(const MapperConfig &);
std::unique_ptr<Mapper> make_mbc6(const MapperConfig &);
std::unique_ptr<Mapper> make_mbc7(const MapperConfig &);
std::unique_ptr<Mapper> make_tama5(const MapperConfig &);

