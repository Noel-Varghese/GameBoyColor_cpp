#include "Mapper.h"
#include "../STATE/StateStream.h"

namespace {
class MMM01 : public Mapper {
public:
  explicit MMM01(const MapperConfig &c) : Mapper(c), ram_(c.ram_bytes, 0) {
    uint32_t banks = c.ram_bytes ? (uint32_t)((c.ram_bytes + 0x1FFF) / 0x2000) : 0;
    ram_mask_ = banks ? pow2_ceil(banks) - 1 : 0;
  }
  const char *name() const override { return "MMM01"; }
  uint8_t readRom(uint16_t addr) const override {
    if (addr >= 0x8000)
      return 0xFF;
    if (!mapped_) {
      uint32_t chip_banks = rom_mask_ + 1;
      uint32_t base = chip_banks >= 2 ? chip_banks - 2 : 0;
      return romBankByte(base + (addr>>14), addr);
    }
    return romBankByte(addr < 0x4000 ? bank0() : bank1(), addr);
  }

  void writeReg(uint16_t addr, uint8_t val) override {
    switch (addr >> 13) {
    case 0: 
      ram_enable_ = (val & 0x0F) == 0x0A;
      if (!mapped_) {
        ram_mask_bits_ = (val >> 4) & 0x03;
        if (val & 0x40)
          mapped_ = true; 
      }
      break;
    case 1: {
      uint8_t locked = rom_bank_mask_;
      rom_low_ = (uint8_t)((rom_low_ & locked) | (val & 0x1F & ~locked));
      if (!mapped_)
        rom_mid_ = (val >> 5) & 0x03;
      break;
    }
    case 2: {
      uint8_t locked = ram_mask_bits_;
      ram_low_ = (uint8_t)((ram_low_ & locked) | (val & 0x03 & ~locked));
      if (!mapped_) {
        ram_high_ = (val >> 2) & 0x03;
        rom_high_ = (val >> 4) & 0x03;
        mode_lock_ = (val & 0x40) != 0;
      }
      break;
    }
    case 3: 
      if (!mode_lock_)
        mbc1_mode_ = (val & 0x01) != 0;
      if (!mapped_) {
        rom_bank_mask_ = (uint8_t)((val >> 1) & 0x1E); 
        multiplex_ = (val & 0x40) != 0;
      }
      break;
    }
  }
  uint8_t readRam(uint16_t addr) const override {
    size_t i;
    if (!ram_enable_ || !ram_idx(addr, i))
      return 0xFF;
    return ram_[i];
  }
  void writeRam(uint16_t addr, uint8_t val) override {
    size_t i;
    if (!ram_enable_ || !ram_idx(addr, i))
      return;

    ram_[i] = val;
    dirty_ = true;
  }
  void state(StateStream &s) override {
    s.io(ram_);
    s.io(mapped_);
    s.io(ram_enable_);
    s.io(ram_mask_bits_);
    s.io(rom_low_);
    s.io(rom_mid_);
    s.io(rom_high_);
    s.io(rom_bank_mask_);
    s.io(ram_low_);
    s.io(ram_high_);
    s.io(mbc1_mode_);
    s.io(mode_lock_);
    s.io(multiplex_);
  }
  std::vector<uint8_t> sav_img(uint64_t) const override { return ram_; }
  bool load_img(const std::vector<uint8_t> &img, uint64_t) override {
    return restoreRam(ram_, img);
  }
  void cheatRam(uint32_t, uint16_t addr, uint8_t val) override {
    size_t i;
    if (ram_idx(addr, i) && ram_[i] != val) { ram_[i] = val; dirty_ = true; }
  }

private:
  
  uint32_t low_eff() const {
    return ((rom_low_ & ~rom_bank_mask_ & 0x1F) == 0) ? (uint32_t)(rom_low_ | 1) : rom_low_;
  }
  
  uint32_t bank0() const {
    uint32_t low = rom_low_ & rom_bank_mask_;
    if (!multiplex_)
      return ((uint32_t)rom_high_ << 7) | ((uint32_t)rom_mid_ << 5) | low;
    uint32_t mid = mbc1_mode_ ? ram_low_ : (ram_low_ & ram_mask_bits_); 
    return ((uint32_t)rom_high_ << 7) | (mid << 5) | low;
  }
  
  uint32_t bank1() const {
    uint32_t mid = multiplex_ ? ram_low_ : rom_mid_;
    return ((uint32_t)rom_high_ << 7) | (mid << 5) | low_eff();
  }
  
  bool ram_idx(uint16_t addr, size_t &idx) const {
    if (ram_.empty() || addr < 0xA000 || addr > 0xBFFF)
      return false;
    uint32_t bank;
    if (multiplex_)
      bank = ((uint32_t)ram_high_ << 2) | rom_mid_;
    else
      bank = ((uint32_t)ram_high_ << 2) | (mbc1_mode_ ? ram_low_ : (ram_low_ & ram_mask_bits_));
    bank &= ram_mask_;
    idx = ((size_t)bank * 0x2000 + (addr & 0x1FFF)) % ram_.size();
    return true;
  }
  
  std::vector<uint8_t> ram_;
  uint32_t ram_mask_ = 0;
  bool mapped_ = false;
  bool ram_enable_ = false;
  uint8_t ram_mask_bits_ = 0; 
  uint8_t rom_low_ = 0;       
  uint8_t rom_mid_ = 0;
  uint8_t rom_high_ = 0;
  uint8_t rom_bank_mask_ = 0; 
  uint8_t ram_low_ = 0;
  uint8_t ram_high_ = 0;
  bool mbc1_mode_ = false;
  bool mode_lock_ = false;
  bool multiplex_ = false;
};
} // namespace

std::unique_ptr<Mapper> make_mmm01(const MapperConfig &c) { return std::unique_ptr<Mapper>(new MMM01(c)); }
