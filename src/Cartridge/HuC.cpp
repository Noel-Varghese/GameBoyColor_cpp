#include "Mapper.h"
#include "../Log/logger.h"
#include "../STATE/StateStream.h"
#include <vector>


namespace {
class HudsonRam {
public:
  explicit HudsonRam(size_t bytes) : ram_(bytes, 0) {
    uint32_t banks = bytes ? (uint32_t)((bytes + 0x1FFF) / 0x2000) : 0;
    mask_ = banks ? Mapper::pow2_ceil(banks) -1: 0;
  }
  bool idx(uint16_t addr, uint8_t bank, size_t &idx) const {
    if (ram_.empty() || addr < 0xA000 || addr > 0xBFFF)
      return false;
    idx = (((size_t)bank & mask_) * 0x2000 + (addr & 0x1FFF)) % ram_.size();
    return true;
  }
  std::vector<uint8_t> ram_;
  uint32_t mask_ = 0;
};
class HuC1 : public Mapper {
public:
  explicit HuC1(const MapperConfig &c) : Mapper(c), hr_(c.ram_bytes) {}
  const char *name() const override { return "HUC1"; }
  uint8_t readRom(uint16_t addr) const override {
    if (addr >= 0x8000)
      return 0xFF;
    return romBankByte(addr < 0x4000 ? 0 : rom_bank_, addr);
  }
  void writeReg(uint16_t addr, uint8_t val) override {
    switch (addr >> 13) {
    case 0:
      ir_mode_ = (val & 0x0F) == 0x0E;
      return;
    case 1:
      rom_bank_ = val & 0x3F;
      break;
    case 2:
      ram_bank_ = val & 0x07;
      break;
    default:
      break;
    }
  }
  uint8_t readRam(uint16_t addr) const override {
    if (addr < 0xA000 || addr > 0xBFFF)
      return 0xFF;
    if (ir_mode_)
      return (uint8_t)(0xC0 | (ir_in_ ? 1 : 0));
    size_t i;
    return hr_.idx(addr, ram_bank_, i) ? hr_.ram_[i] : 0xFF;
  }
  void writeRam(uint16_t addr, uint8_t val) override {
    if (addr < 0xA000 || addr > 0xBFFF)
      return;
    if (ir_mode_) {
      ir_out_ = (val & 0x01) != 0;
      return;
    }
    size_t i;
    if (hr_.idx(addr, ram_bank_, i)) {
      hr_.ram_[i] = val;
      dirty_ = true;
    }
  }
  void set_ir_ip(bool light) override { ir_in_ = light; }
  void state(StateStream &s) override {
    s.io(hr_.ram_);
    s.io(rom_bank_);
    s.io(ram_bank_);
    s.io(ir_mode_);
    s.io(ir_in_);
    s.io(ir_out_);
  }
  bool ir_op() const override { return ir_out_; }
  std::vector<uint8_t> sav_img(uint64_t) const override { return hr_.ram_; }
  bool load_img(const std::vector<uint8_t> &img, uint64_t) override {
    return restoreRam(hr_.ram_, img);
  }
  void cheatRam(uint32_t bank, uint16_t addr, uint8_t val) override {
    size_t i;
    if (hr_.idx(addr, bank, i) && hr_.ram_[i] != val) { hr_.ram_[i] = val; dirty_ = true; }
  }

private:
  HudsonRam hr_;
  uint8_t rom_bank_ = 1;
  uint8_t ram_bank_ = 0;
  bool ir_mode_ = false;
  bool ir_in_ = false;
  bool ir_out_ = false;
};
  
class HuC3 : public Mapper {
public:
  explicit HuC3(const MapperConfig &c) : Mapper(c), hr_(c.ram_bytes) {
    for (auto &n : nib_)
      n = 0;
  }
  const char *name() const override { return "HuC3"; }
  uint8_t readRom(uint16_t addr) const override {
    if (addr >= 0x8000)
      return 0xFF;
    return romBankByte(addr < 0x4000 ? 0 : rom_bank_, addr);
  }
  void writeReg(uint16_t addr, uint8_t val) override {
    switch (addr >> 13) {
    case 0:
      mode_ = val & 0x0F;
      break;
    case 1:
      rom_bank_ = val & 0x7F; 
      break;
    case 2:
      ram_bank_ = val & 0x0F; 
      break;
    default:
      break; 
    }
  }

  uint8_t readRam(uint16_t addr) const override {
    if (addr < 0xA000 || addr > 0xBFFF)
      return 0xFF;
    switch (mode_) {
    case 0x0:
    case 0xA: {
      size_t i;
      return hr_.idx(addr, ram_bank_, i) ? hr_.ram_[i] : 0xFF;
    }
    case 0xB:
      return (uint8_t)(0x80 | mailbox_);
    case 0xC:
      return (uint8_t)(0x80 | (mailbox_ & 0x70) | result_);
    case 0xD:
      return 0xFF; 
    case 0xE:
      return (uint8_t)(0xC0 | (ir_in_ ? 1 : 0));
    default:
      return 0xFF; // open bus
    }
  }
  void writeRam(uint16_t addr, uint8_t v) override {
    if (addr < 0xA000 || addr > 0xBFFF)
      return;
    switch (mode_) {
    case 0xA: {
      size_t i;
      if (hr_.idx(addr, ram_bank_, i)) {
        hr_.ram_[i] = v;
        dirty_ = true;
      }
      break;
    }
    case 0xB:
      mailbox_ = v & 0x7F; 
      break;
    case 0xD:
      if (!(v & 0x01))
        execute();
      break;
    case 0xE:
      ir_out_ = (v & 0x01) != 0;
      break;
    default:
      break; 
    }
  }
  void tick(uint32_t dots) override {
    sub_ += dots;
    while (sub_ >= MINUTE_DOTS) {
      sub_ -= MINUTE_DOTS;
      AdvanceMinutes(1);
    }
  }
  void set_ir_ip(bool light) override { ir_in_ = light; }
  void state(StateStream &s) override {
    s.io(hr_.ram_);
    s.io(rom_bank_);
    s.io(ram_bank_);
    s.io(mode_);
    s.io(nib_);
    s.io(idx_);
    s.io(mailbox_);
    s.io(result_);
    s.io(sub_, 0, MINUTE_DOTS - 1);
    s.io(tone_armed_);
    s.io(ir_in_);
    s.io(ir_out_);
  }
  bool ir_op() const override { return ir_out_; }
  void setToneCallback(void (*cb)(uint8_t)) override {tone_cb_ = cb;}
  std::vector<uint8_t> sav_img(uint64_t HostNow) const override {
    std::vector<uint8_t> out = hr_.ram_;
    for (int i = 0; i < 128; i++)
      out.push_back((uint8_t)((nib_[2 * i] & 0xF) | (nib_[2 * i + 1] << 4)));
    for (int i = 0; i < 8; i++)
      out.push_back((uint8_t)(HostNow >> (8 * i)));
    return out;
  }
  bool load_img(const std::vector<uint8_t> &img, uint64_t HostNow) override {
    if (!restoreRam(hr_.ram_, img))
      return false;
    size_t o = hr_.ram_.size();
    if (img.size() < o + 136)
      return true; 
    for (int i = 0; i < 128; i++) {
      nib_[2 * i] = img[o + i] & 0xF;
      nib_[2 * i + 1] = img[o + i] >> 4;
    }
    uint64_t stamp = 0;
    for (int i = 0; i < 8; i++)
      stamp |= (uint64_t)img[o + 128 + i] << (8 * i);
    if (HostNow > stamp) {
      uint64_t elapsed = HostNow - stamp;
      AdvanceMinutes(elapsed / 60);
      sub_ = (uint32_t)((elapsed % 60) * (MINUTE_DOTS / 60));
    }
    return true;
  }
  void cheatRam(uint32_t bank, uint16_t addr, uint8_t val) override {
    size_t i;
    if (hr_.idx(addr, bank, i) && hr_.ram_[i] != val) { hr_.ram_[i] = val; dirty_ = true; }
  }

private:
  static constexpr uint32_t MINUTE_DOTS = 60u * 4194304u;
  static constexpr uint32_t DAY_MASK = 0xFFF;

  uint32_t get12(int at) const { return nib_[at] | (nib_[at + 1] << 4) | (nib_[at + 2] << 8); }
  void set12(int at, uint32_t v) {
    nib_[at] = v & 0xF;
    nib_[at + 1] = (v >> 4) & 0xF;
    nib_[at + 2] = (v >> 8) & 0xF;
  }
  void AdvanceMinutes(uint64_t n) {
    uint64_t total = (uint64_t)get12(0x13) * 1440 + get12(0x10) + n;
    set12(0x10, (uint32_t)(total % 1440));
    set12(0x13, (uint32_t)((total / 1440) & DAY_MASK));
  }
  void execute() {
    uint8_t cmd = (mailbox_ >> 4) & 0x07, arg = mailbox_ & 0x0F;
    uint8_t result = 0;
    switch (cmd) {
    case 0: 
    case 1: 
      result = nib_[idx_];
      if (cmd & 1)
        idx_++;
      break;
    case 2: 
    case 3: 
      nib_[idx_] = arg;
      if (cmd & 1)
        idx_++;
      dirty_ = true;
      break;
    case 4:
      idx_ = (uint8_t)((idx_ & 0xF0) | arg);
      break;
    case 5:
      idx_ = (uint8_t)((idx_ & 0x0F) | (arg << 4));
      break;
    case 6:
      result = 1; 
      extended(arg);
      break;
    default:
      break; 
    }
    result_ = result & 0x0F;
  }
  void extended(uint8_t arg) {
    switch (arg) {
    case 0:
      for (int i = 0; i < 7; i++)
        nib_[i] = nib_[0x10 + i];
      break;
    case 1: {
      uint64_t before = (uint64_t)get12(0x13) * 1440 + get12(0x10);
      for (int i = 0; i < 7; i++)
        nib_[0x10 + i] = nib_[i];
      uint64_t after = (uint64_t)get12(0x13) * 1440 + get12(0x10);
      const uint64_t span = (uint64_t)(DAY_MASK + 1) * 1440;
      uint64_t event = (uint64_t)get12(0x5B) * 1440 + get12(0x58);
      event = (event + after + span - before % span) % span;
      set12(0x58, (uint32_t)(event % 1440));
      set12(0x5B, (uint32_t)(event / 1440));
      sub_ = 0; 
      dirty_ = true;
      break;
    }      
    case 2:
      break;
    case 0xE:
      if (tone_armed_) {
        tone_armed_ = false;
        if (nib_[0x27] == 1 && tone_cb_)
          tone_cb_(nib_[0x26] & 0x03);
      } else {
	tone_armed_ = true;
      }
      return;
    default:
      break;
    }
    tone_armed_ = false;
  }
  HudsonRam hr_;
  uint8_t rom_bank_ = 1;
  uint8_t ram_bank_ = 0;
  uint8_t mode_ = 0;
  uint8_t nib_[256];
  uint8_t idx_ = 0;
  uint8_t mailbox_ = 0;
  uint8_t result_ = 0;
  uint32_t sub_ = 0;
  bool tone_armed_ = false;
  bool ir_in_ = false;
  bool ir_out_ = false;
  void (*tone_cb_)(uint8_t) = nullptr;
};
  
} // namespace


std::unique_ptr<Mapper> make_huc1(const MapperConfig &c) { return std::unique_ptr<Mapper>(new HuC1(c)); }
std::unique_ptr<Mapper> make_huc3(const MapperConfig &c) { return std::unique_ptr<Mapper>(new HuC3(c)); }
