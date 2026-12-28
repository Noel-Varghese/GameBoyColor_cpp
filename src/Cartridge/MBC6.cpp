#include "Mapper.h"
#include "../STATE/StateStream.h"
#include <cstring>
#include <vector>

namespace {
  constexpr size_t FLASH_SIZE = 0x100000;
  constexpr size_t SECTOR_SIZE = 0x20000;
  constexpr size_t HIDDEN_SIZE = 0x100;
  constexpr size_t RAM_SIZE = 0x8000;

  class MBC6 : public Mapper {
  public:
    explicit MBC6(const MapperConfig &c)
        : Mapper(c), ram_(RAM_SIZE, 0), flash_(FLASH_SIZE, 0xFF),
          hidden_(HIDDEN_SIZE, 0xFF) {
      rom8_mask_ = (rom_mask_ + 1) * 2 - 1;
    }
     const char *name() const override { return "MBC6"; }
     size_t RamSize() const override { return RAM_SIZE; }

     uint8_t readRom(uint16_t addr) const override {
       if (addr >= 0x8000)
         return 0xFF;
       if (addr < 0x4000)
         return romByte(addr);
       bool b = addr >= 0x6000;
       uint8_t bank = b ? bank_b_ : bank_a_;
       bool flash = b ? flash_b_ : flash_a_;
       if (flash) {
	 if (!flash_enable_)
	   return 0xFF; // chip enable is off, nothing drives the bus
	 return flashRead(chip_addr(bank, addr));
       }
       return romByte((size_t)(bank & rom8_mask_) * 0x2000 + (addr & 0x1FFF));
     }
     void writeReg(uint16_t addr, uint8_t val) override {
       if (addr >= 0x8000)
         return;
       if (addr >= 0x4000) {
         bool b = addr >= 0x6000;
         if ((b ? flash_b_ : flash_a_) && flash_enable_)
           flash_write(chip_addr(b ? bank_b_ : bank_a_, addr), val);
	 return;
       }
       switch (addr >> 10) {
	 case 0x0: ram_enable_ = (val & 0x0F) == 0x0A; break;     // 0000-03FF
       case 0x1: ram_bank_a_ = val & 0x07; break;                 // 0400-07FF
       case 0x2: ram_bank_b_ = val & 0x07; break;                 // 0800-0BFF
       case 0x3: flash_enable_ = (val & 0x01) != 0; break;        // 0C00-0FFF
       case 0x4: flash_we_ = (val & 0x01) != 0; break;            // 1000
       case 0x8: case 0x9: bank_a_ = val & 0x7F; break;           // 2000-27FF
       case 0xA: case 0xB: flash_a_ = (val & 0x08) != 0; break;   // 2800-2FFF  00 = ROM, 08 = flash
       case 0xC: case 0xD: bank_b_ = val & 0x7F; break;           // 3000-37FF
       case 0xE: case 0xF: flash_b_ = (val & 0x08) != 0; break;   // 3800-3FFF
       default: break;
       }
     }
     uint8_t readRam(uint16_t addr) const override {
       if (!ram_enable_ || addr < 0xA000 || addr > 0xBFFF)
         return 0xFF;
       return ram_[ram_idx(addr)];
     }
    
     void writeRam(uint16_t addr, uint8_t val) override {
       if (!ram_enable_ || addr < 0xA000 || addr > 0xBFFF)
	 return;
       ram_[ram_idx(addr)] = val;
       dirty_ = true;
     }
    
    void state(StateStream &s) override {
       s.io(ram_);
       s.io(flash_);
       s.io(hidden_);
       s.io(ram_enable_);
       s.io(flash_enable_);
       s.io(flash_we_);
       s.io(ram_bank_a_);
       s.io(ram_bank_b_);
       s.io(bank_a_);
       s.io(bank_b_);
       s.io(flash_a_);
       s.io(flash_b_);
       s.io(s0_protect_);
       s.ioEnum(mode_, Mode::ProgramHidden);
       s.ioEnum(family_, Family::Hidden);
       s.io(step_, 0, 2);
       s.io(prog_active_);
       s.io(prog_fresh_);
       s.io(prog_page_, 0, FLASH_SIZE - 128);
       s.io(prog_buf_);
       s.io(prog_written_);
    }
    
     std::vector<uint8_t> sav_img(uint64_t) const override {
       std::vector<uint8_t> out(ram_);
       out.insert(out.end(), flash_.begin(), flash_.end());
       out.insert(out.end(), hidden_.begin(), hidden_.end());
       out.push_back(s0_protect_ ? 1 : 0);
       return out;
     }
    bool load_img(const std::vector<uint8_t> &img, uint64_t) override {
      if (!restoreRam(ram_, img))
	return false;
      if (img.size() >= RAM_SIZE + FLASH_SIZE)
	std::copy(img.begin() + RAM_SIZE, img.begin() + RAM_SIZE + FLASH_SIZE, flash_.begin());
      if (img.size() >= RAM_SIZE + FLASH_SIZE + HIDDEN_SIZE)
	std::copy(img.begin() + RAM_SIZE + FLASH_SIZE, img.begin() + RAM_SIZE + FLASH_SIZE + HIDDEN_SIZE, hidden_.begin());
      if (img.size() >= RAM_SIZE + FLASH_SIZE + HIDDEN_SIZE + 1)
	s0_protect_ = (img[RAM_SIZE + FLASH_SIZE + HIDDEN_SIZE] & 1) != 0;
      return true;
    }
    
    void cheatRam(uint32_t, uint16_t addr, uint8_t val) override {
      if (addr < 0xA000 || addr > 0xBFFF) return;
      const size_t i = ram_idx(addr);
      if (ram_[i] != val) { ram_[i] = val; dirty_ = true; }
    }
  private:
    enum class Mode { Read, Id, Status, HiddenRead, Program, ProgramHidden };
    enum class Family { None, Erase, Protect, Hidden };

    static uint32_t chip_addr(uint8_t bank, uint16_t addr) {
      return (uint32_t)(bank & 0x7F) * 0x2000 + (addr & 0x1FFF);
    }
    size_t ram_idx(uint16_t addr) const {
      uint8_t bank = addr < 0xB000 ? ram_bank_a_ : ram_bank_b_;
      return ((size_t)bank * 0x1000 + (addr & 0x0FFF)) % ram_.size();
    }
    uint8_t flashRead(uint32_t ca) const {
      switch (mode_) {
      case Mode::Id:
        return (ca & 1) ? 0x81 : 0xC2;
      case Mode::HiddenRead:
	return hidden_[ca & 0xFF];
      case Mode::Status:
      case Mode::Program:
      case Mode::ProgramHidden:
	return (uint8_t)(0x80 | (s0_protect_ ? 0x02 : 0));
      default:
	return flash_[ca];
      }
    }

    bool sector0_writable() const { return flash_we_ && !s0_protect_; }
    void reset_sequence() {
      family_ = Family::None;
      step_ = 0;
    }
    void to_read_mode() {
      mode_ = Mode::Read;
      prog_active_ = false;
      reset_sequence();
    }

    void flash_write(uint32_t ca, uint8_t v) {
      if (mode_ == Mode::Program || mode_ == Mode::ProgramHidden) {
	program_write(ca, v); 
	return;
      }
      if (v == 0xF0) { 
	to_read_mode();
	return;
      }
      const bool at5555 = (ca & 0x7FFF) == 0x5555, at2aaa = (ca & 0x7FFF) == 0x2AAA;
      switch (step_) {
      case 0:
	if (at5555 && v == 0xAA)
	  step_ = 1;
	else
	  reset_sequence();
	return;
      case 1:
	if (at2aaa && v == 0x55)
	  step_ = 2;
	else if (at5555 && v == 0xAA) 
	  step_ = 1, family_ = Family::None;
	else
	  reset_sequence();
	return;
      default:
	break;
      }
      Family fam = family_;
      reset_sequence();
      if (fam == Family::None) {
	if (!at5555)
	  return;
	switch (v) {
	case 0x80: family_ = Family::Erase; break;
	case 0x60: family_ = Family::Protect; break;
	case 0x77: family_ = Family::Hidden; break;
	case 0x90: mode_ = Mode::Id; break;
	case 0xA0: mode_ = Mode::Program; prog_active_ = false; prog_fresh_ = true; break;
	default: break;
	}
      } else if (fam == Family::Erase) {
	if (v == 0x30) {
	  erase_sector(ca >> 17);
	} else if (v == 0x10 && at5555) {
	  for (size_t s = 0; s < 8; s++)
	    if (s != 0 || sector0_writable())
	      erase_sector(s);
	  mode_ = Mode::Status;
	}
      } else if (fam == Family::Protect) {
	if (!at5555)
	  return;
	switch (v) {
	case 0x04: // erase hidden region
	  if (flash_we_) {
	    std::memset(hidden_.data(), 0xFF, hidden_.size());
	    dirty_ = true;
	  }
	  mode_ = Mode::Status;
	  break;
	case 0xE0: mode_ = Mode::ProgramHidden; prog_active_ = false; prog_fresh_ = true; break;
	case 0x40: // unprotect sector 0
	  if (flash_we_ && s0_protect_) {
	    s0_protect_ = false;
	    dirty_ = true;
	  }
	  mode_ = Mode::Status;
	  break;
	case 0x20: // protect sector 0
	  if (flash_we_ && !s0_protect_) {
	    s0_protect_ = true;
	    dirty_ = true;
	  }
	  mode_ = Mode::Status;
	  break;
	default: break;
	}
      } else if (fam == Family::Hidden) {
	if (v == 0x77 && at5555)
	  mode_ = Mode::HiddenRead;
      }
    }
    void erase_sector(size_t s) {
      if (s >= 8 || (s == 0 && !sector0_writable())) {
        mode_ = Mode::Status;
	return;
      }
      std::memset(flash_.data() + s * SECTOR_SIZE, 0xFF, SECTOR_SIZE);
      dirty_ = true;
      mode_ = Mode::Status;
    }
    void program_write(uint32_t ca, uint8_t v) {
      uint32_t page = ca & ~0x7Fu;
      unsigned off = ca & 0x7F;
      if (v == 0xF0) {
	bool can_be_data = prog_active_ ? page == prog_page_ : prog_fresh_;
	bool commit = prog_active_ && page == prog_page_ && off == 0x7F && prog_written_[0x7F];
	if (!can_be_data || commit) {
	  to_read_mode();
	  return;
	}
      }
      prog_fresh_ = false;
      if (!prog_active_ || page != prog_page_) {
	prog_active_ = true;
	prog_page_ = page;
	std::memset(prog_written_, 0, sizeof(prog_written_));
      }
      if (off == 0x7F && prog_written_[0x7F]) {
	commit_page();
	return;
      }
      prog_buf_[off] = v;
      prog_written_[off] = 1;
    }

    void commit_page() {
      bool hidden = mode_ == Mode::ProgramHidden;
      bool allowed = hidden ? flash_we_ : (prog_page_ >= SECTOR_SIZE || sector0_writable());
      if (allowed) {
	for (unsigned i = 0; i < 128; i++) {
	  if (!prog_written_[i])
	    continue;
	  if (hidden)
	    hidden_[(prog_page_ + i) & 0xFF] &= prog_buf_[i];
	  else
	    flash_[prog_page_ + i] &= prog_buf_[i];
	}
	dirty_ = true;
      }
      prog_active_ = false;
    }
    std::vector<uint8_t> ram_, flash_, hidden_;
    uint32_t rom8_mask_ = 0;
    bool ram_enable_ = false, flash_enable_ = false, flash_we_ = false;
    uint8_t ram_bank_a_ = 0, ram_bank_b_ = 0;
    uint8_t bank_a_ = 2, bank_b_ = 3; 
    bool flash_a_ = false, flash_b_ = false;
    bool s0_protect_ = false; 

    Mode mode_ = Mode::Read;
    Family family_ = Family::None;
    int step_ = 0;
    bool prog_active_ = false;
    bool prog_fresh_ = false; 
    uint32_t prog_page_ = 0;
    uint8_t prog_buf_[128] = {0};
    uint8_t prog_written_[128] = {0};
  };
  } // namespace

std::unique_ptr<Mapper> make_mbc6(const MapperConfig &c) { return std::unique_ptr<Mapper>(new MBC6(c)); }
