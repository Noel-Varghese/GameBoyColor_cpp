#include "Mapper.h"
#include "../STATE/StateStream.h"
#include <cmath>

namespace {
class EEPROM93LC56 {
public:
  EEPROM93LC56() {
    for (auto &w : words_)
      w = 0xFFFF;
  }
  uint8_t pins() const {
    return (uint8_t)((cs_ ? 0x80 : 0) | (clk_ ? 0x40 : 0) | (di_ ? 0x02 : 0) | ((do_ || !cs_) ? 0x01 : 0));
  }
  bool writePins(uint8_t val) {
    bool cs = (val & 0x80) != 0, clk = (val & 0x40) != 0, di = (val & 0x02) != 0;
    bool changed = false;
    if (!cs) {
      state_ = State::Idle;
      bits_ = 0;
    } else {
      if (!cs_) {
        state_ = State::Idle;
        bits_ = 0;
        do_ = true;
      }
      if(clk && !clk_)changed = clock(di);
    }
    cs_ = cs;
    clk_ = clk;
    di_ = di;
    return changed;
  }

  void state(StateStream &s) {
    s.io(words_);
    s.ioEnum(state_, State::Done);
    s.io(cs_);
    s.io(clk_);
    s.io(di_);
    s.io(do_);
    s.io(write_enable_);
    s.io(wral_);
    s.io(bits_, 0, 16);
    s.io(cmd_);
    s.io(shift_);
    s.io(addr_, 0, 127);
  }
  
  uint8_t byte(size_t i) const {
    return (uint8_t)(i & 1 ? words_[i >> 1] >> 8 : words_[i >> 1] & 0xFF);
  }
  void setByte(size_t i, uint8_t val) {
    uint16_t &w = words_[(i >> 1) & 0x7F];
    w = (i & 1) ? (uint16_t)((w & 0x00FF) | (val << 8)) : (uint16_t)((w & 0xFF00) | val);
  }

private:
  enum class State { Idle, Command, ReadOut, DataIn, Done };
  bool clock(bool di) {
    switch (state_) {
    case State::Idle:
      if (di) {
        state_ = State::Command;
        bits_ = 0;
        cmd_ = 0;
      }
      return false;
    case State::Command:
      cmd_ = (uint16_t)((cmd_ << 1) | (di ? 1 : 0));
      if (++bits_ == 10)
        return decode();
      return false;
    case State::ReadOut:
      do_ = (shift_ & 0x8000) != 0;
      shift_ = (uint16_t)(shift_ << 1);
      if (++bits_ == 16) { 
        addr_ = (addr_ + 1) & 0x7F;
        shift_ = words_[addr_];
        bits_ = 0;
      }
      return false;
    case State::DataIn:
      shift_ = (uint16_t)((shift_ << 1) | (di ? 1 : 0));
      if (++bits_ == 16) {
        bool changed = false;
        if (write_enable_) {
          if (wral_) {
            for (auto &w : words_) w = shift_;
          } else {
            words_[addr_] = shift_;
          }
          changed = true;
        }
        state_ = State::Done;
        do_ = true; 
        return changed;
      }
      return false;
    case State::Done:
      return false;
    }
    return false;
  }
  bool decode() {
    unsigned op = (cmd_ >> 8) & 3;
    addr_ = cmd_ & 0x7F;
    bool changed = false;
    wral_ = false;
    switch (op) {
    case 2: 
      shift_ = words_[addr_];
      bits_ = 0;
      do_ = false;
      state_ = State::ReadOut;
      return false;
    case 1: 
      shift_ = 0;
      bits_ = 0;
      state_ = State::DataIn;
      return false;
    case 3: 
      if (write_enable_) {
        words_[addr_] = 0xFFFF;
        changed = true;
      }
      break;
    default: 
      switch ((cmd_ >> 6) & 3) {
      case 3: write_enable_ = true; break;  
      case 0: write_enable_ = false; break; 
      case 2:                               
        if (write_enable_) {
          for (auto &w : words_) w = 0xFFFF;
          changed = true;
        }
        break;
      case 1: 
        wral_ = true;
        shift_ = 0;
        bits_ = 0;
        state_ = State::DataIn;
        return false;
      }
      break;
    }
    state_ = State::Done;
    do_ = true;
    return changed;
  }
  uint16_t words_[128];
  State state_ = State::Idle;
  bool cs_ = false, clk_ = false, di_ = false, do_ = true;
  bool write_enable_ = false; 
  bool wral_ = false;
  int bits_ = 0;
  uint16_t cmd_ = 0, shift_ = 0;
  uint8_t addr_ = 0;
};
class MBC7 : public Mapper {
public:
  explicit MBC7(const MapperConfig &c) : Mapper(c) {}
  const char *name() const override { return "MBC7"; }
  size_t RamSize() const override { return 256; }

  uint8_t readRom(uint16_t addr) const override {
    if (addr >= 0x8000)
      return 0xFF;
    return romBankByte(addr < 0x4000 ? 0 : rom_bank_, addr);
  }

  void writeReg(uint16_t addr, uint8_t v) override {
    switch (addr >> 13) {
    case 0: ram_en1_ = (v & 0x0F) == 0x0A; break;
    case 1: rom_bank_ = v & 0x7F; break; 
    case 2: ram_en2_ = v == 0x40; break;
    default: break;
    }
  }
  uint8_t readRam(uint16_t addr) const override {
    if (!(ram_en1_ && ram_en2_) || addr < 0xA000 || addr >= 0xB000)
      return 0xFF; 
    switch ((addr >> 4) & 0x0F) {
    case 2: return (uint8_t)(x_ & 0xFF);
    case 3: return (uint8_t)(x_ >> 8);
    case 4: return (uint8_t)(y_ & 0xFF);
    case 5: return (uint8_t)(y_ >> 8);
    case 6: return 0x00;
    case 8: return eeprom_.pins();
    default: return 0xFF; 
    }
  }
  
  void writeRam(uint16_t addr, uint8_t v) override {
    if (!(ram_en1_ && ram_en2_) || addr < 0xA000 || addr >= 0xB000)
      return;
    switch ((addr >> 4) & 0x0F) {
    case 0:
      if (v == 0x55) { 
        x_ = y_ = 0x8000;
        latch_ready_ = true;
      }
      break;
    case 1:
      if (v == 0xAA && latch_ready_) {
        latch_ready_ = false;
        x_ = sample(0x81D0 - 0x70 * tilt_right_);
        y_ = sample(0x81D0 + 0x70 * tilt_up_);
      }
      break;
    case 8:
      if (eeprom_.writePins(v))
        dirty_ = true;
      break;
    default:
      break;
    }
  }
  void set_tilt(float rght, float up) override {
    tilt_right_ = clamp1(rght);
    tilt_up_ = clamp1(up);
  }

  void state(StateStream &s) override {
    eeprom_.state(s);
    s.io(rom_bank_);
    s.io(ram_en1_);
    s.io(ram_en2_);
    s.io(latch_ready_);
    s.io(x_);
    s.io(y_);
  }

  std::vector<uint8_t> sav_img(uint64_t) const override {
    std::vector<uint8_t> out(256);
    for (size_t i = 0; i < 256; i++)
      out[i] = eeprom_.byte(i);
    return out;
  }
  bool load_img(const std::vector<uint8_t> &img, uint64_t) override {
    if (img.size() < 256)
      return false;
    for (size_t i = 0; i < 256; i++)
      eeprom_.setByte(i, img[i]);
    return true;
  }
  private:
  static float clamp1(float f) { return f < -1.f ? -1.f : (f > 1.f ? 1.f : f); }
  static uint16_t sample(float v) { return (uint16_t)std::lround(v); }

  EEPROM93LC56 eeprom_;
  uint8_t rom_bank_ = 1; 
  bool ram_en1_ = false, ram_en2_ = false;
  bool latch_ready_ = true;
  uint16_t x_ = 0x8000, y_ = 0x8000;
  float tilt_right_ = 0.f, tilt_up_ = 0.f;
};
} // namespace

std::unique_ptr<Mapper> make_mbc7(const MapperConfig &c) {
  return std::unique_ptr<Mapper>(new MBC7(c));
}
