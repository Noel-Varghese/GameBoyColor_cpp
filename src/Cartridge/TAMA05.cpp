#include "Mapper.h"
#include "../STATE/StateStream.h"

namespace {

  enum Reg : uint8_t { BANK_LO = 0, BANK_HI = 1, WRITE_LO = 4, WRITE_HI = 5, CMD = 6, ADDR_LO = 7, REG_COUNT = 8,
		       READ_ACTIVE = 0xA, READ_LO = 0xC, READ_HI = 0xD };
  enum Rtc : uint8_t { SEC1 = 0, SEC10, MIN1, MIN10, HOUR1, HOUR10, WEEK, DAY1, DAY10, MON1, MON10, YEAR1, YEAR10, PAGE_REG = 0xD };
  constexpr uint8_t ALARM_24H = 0xA, ALARM_LEAP = 0xB;

  
  const uint8_t kMask[2][16] = {
    {0xF, 0x7, 0xF, 0x7, 0xF, 0x3, 0x7, 0xF, 0x3, 0xF, 0x1, 0xF, 0xF, 0x0, 0x0, 0x0},
    {0x0, 0x0, 0xF, 0x7, 0xF, 0x3, 0x7, 0xF, 0x3, 0x0, 0x1, 0x3, 0x0, 0x0, 0x0, 0x0}};

  class TAMA05 : public Mapper {
  public:
    explicit TAMA05(const MapperConfig &c) : Mapper(c) {
      for (auto &r : regs_) r = 0;
      for (auto &p : page_) for (auto &n : p) n = 0;
      for (auto &b : ram_) b = 0;
    }
    const char *name() const override { return "TAMA5"; }
    size_t RamSize() const override { return 32; }

    uint8_t readRom(uint16_t addr) const override {
      if (addr >= 0x8000)
	return 0xFF;
      return romBankByte(addr < 0x4000 ? 0 : rom_bank_, addr);
    }
    void writeReg(uint16_t, uint8_t) override {} 

    uint8_t readRam(uint16_t addr) const override {
      if (addr < 0xA000 || addr > 0xBFFF || (addr & 1))
	return 0xFF;
      if (reg_ != READ_LO && reg_ != READ_HI)
	return 0xF1; 
      uint8_t value = 0xF0;
      uint8_t address = (uint8_t)(((regs_[CMD] & 1) << 4) | regs_[ADDR_LO]);
      switch (regs_[CMD] >> 1) {
      case 1: value = ram_[address]; break;
      case 2:
	if (address == 0x06)
	  value = (uint8_t)((page_[0][MIN10] << 4) | page_[0][MIN1]);
	else if (address == 0x07)
	  value = (uint8_t)((page_[0][HOUR10] << 4) | page_[0][HOUR1]);
	else
	  value = address;
	break;
      case 4:
	if (reg_ == READ_HI)
	  break; 
	else {
	  uint8_t ra = regs_[WRITE_LO];
	  if (ra > PAGE_REG)
	    value = 0;
	  else if (regs_[ADDR_LO] & 1)
	    value = page_read((regs_[ADDR_LO] >> 1) & 3, ra);
	}
	break;
      default: break;
      }
      if (reg_ == READ_HI)
	value >>= 4;
      return (uint8_t)(value | 0xF0);
    }

    void writeRam(uint16_t addr, uint8_t val) override {
      if (addr < 0xA000 || addr > 0xBFFF)
	return;
      if (addr & 1) {
	reg_ = val & 0x0F; 
	return;
      }
      if (reg_ >= REG_COUNT)
	return;
      regs_[reg_] = val & 0x0F;
      switch (reg_) {
      case BANK_LO:
      case BANK_HI:
	rom_bank_ = (uint8_t)(regs_[BANK_LO] | (regs_[BANK_HI] << 4));
	break;
      case ADDR_LO:
	RunCommand();
	break;
      default: break;
      }
    }

    void tick(uint32_t dots) override {
      if (!timer_on_)
	return;
      sub_ += dots;
      while (sub_ >= 4194304u) {
	sub_ -= 4194304u;
	TickSec();
      }
    }

    void state(StateStream &s) override {
      s.io(rom_bank_);
      s.io(reg_, 0, 15);
      s.io(regs_);
      s.io(ram_);
      s.io(page_);
      s.io(timer_on_);
      s.io(alarm_on_);
      s.io(sub_, 0, 4194303);
    }

    std::vector<uint8_t> sav_img(uint64_t host_now) const override {
      std::vector<uint8_t> out(ram_, ram_ + 32);
      for (int p = 0; p < 4; p++)
	for (int i = 0; i < 8; i++)
	  out.push_back((uint8_t)(page_read(p, 2 * i) | (page_read(p, 2 * i + 1) << 4)));
      for (int i = 0; i < 8; i++)
	out.push_back((uint8_t)(host_now >> (8 * i)));
      return out;
    }
    bool load_img(const std::vector<uint8_t> &img, uint64_t HostNow) override {
      if (img.size() < 32)
	return false;
      for (int i = 0; i < 32; i++)
	ram_[i] = img[i];
      if (img.size() < 32 + 32 + 8)
	return true;
      for (int p = 0; p < 4; p++)
	for (int i = 0; i < 8; i++) {
	  uint8_t b = img[32 + p * 8 + i];
	  page_[p][2 * i] = b & 0xF;
	  page_[p][2 * i + 1] = b >> 4;
	}
      timer_on_ = (page_[0][PAGE_REG] & 0x8) != 0;
      alarm_on_ = (page_[0][PAGE_REG] & 0x4) != 0;
      for (int p = 0; p < 4; p++)
	page_[p][PAGE_REG] = 0;
      uint64_t stamp = 0;
      for (int i = 0; i < 8; i++)
	stamp |= (uint64_t)img[32 + 32 + i] << (8 * i);
      if (timer_on_ && HostNow > stamp)
	AdvanceSecond(HostNow - stamp);
      return true;
    }

  private:
    uint8_t page_read(int p, int r) const {
      if (r == PAGE_REG)
	return (uint8_t)(p | (alarm_on_ ? 0x4 : 0) | (timer_on_ ? 0x8 : 0));
      return page_[p][r & 0xF];
    }

    void RunCommand() {
      uint8_t address = (uint8_t)(((regs_[CMD] & 1) << 4) | regs_[ADDR_LO]);
      uint8_t out = (uint8_t)((regs_[WRITE_HI] << 4) | regs_[WRITE_LO]);
      switch (regs_[CMD] >> 1) {
      case 0: 
	ram_[address] = out;
	dirty_ = true;
	break;
      case 1: 
	break;
      case 2:
	switch (address) {
	case 0x00: timer_on_ = false; break;
	case 0x01:
	  timer_on_ = true;
	  page_[0][SEC1] = page_[0][SEC10] = 0;
	  sub_ = 0;
	  break;
	case 0x04:
	  page_[0][MIN1] = out & 0xF;
	  page_[0][MIN10] = out >> 4;
	  break;
	case 0x05:
	  page_[0][HOUR1] = out & 0xF;
	  page_[0][HOUR10] = out >> 4;
	  break;
	case 0x10: alarm_on_ = false; break;
	case 0x11: alarm_on_ = true; break;
	default: break; 
	}
	dirty_ = true;
	break;
      case 4: {
	uint8_t r = regs_[WRITE_LO];
	if (r >= PAGE_REG || (regs_[ADDR_LO] & 1))
	  break; 
	uint8_t p = (regs_[ADDR_LO] >> 1) & 3, v = regs_[WRITE_HI];
	if (p < 2)
	  v &= kMask[p][r];
	page_[p][r] = v;
	dirty_ = true;
	break;
      }
      default: break;
      }
    }

    uint8_t t(uint8_t lo, uint8_t hi, uint8_t hi_mask = 0xF) const { return (uint8_t)(page_[0][lo] + 10 * (page_[0][hi] & hi_mask)); }
    void put(uint8_t lo, uint8_t hi, unsigned v, uint8_t hi_keep = 0) {
      page_[0][lo] = v % 10;
      page_[0][hi] = (uint8_t)(((v / 10) & 0xF) | hi_keep);
    }
    bool mode24() const { return page_[1][ALARM_24H] & 1; }
    bool leap() const { return (page_[1][ALARM_LEAP] & 3) == 0; }
    unsigned days_in_month(unsigned m) const {
      static const uint8_t d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
      return (m == 2 && leap()) ? 29 : (m >= 1 && m <= 12 ? d[m - 1] : 31);
    }

    void AdvanceDay() {
      page_[0][WEEK] = (uint8_t)((page_[0][WEEK] + 1) % 7);
      unsigned day = t(DAY1, DAY10, 3) + 1, mon = t(MON1, MON10, 1), year = t(YEAR1, YEAR10);
      if (day > days_in_month(mon)) {
	day = 1;
	if (++mon > 12) {
	  mon = 1;
	  year = (year + 1) % 100;
	  page_[1][ALARM_LEAP] = (uint8_t)((page_[1][ALARM_LEAP] + 1) & 3);
	}
      }
      put(DAY1, DAY10, day);
      put(MON1, MON10, mon);
      put(YEAR1, YEAR10, year);
    }

    void TickSec() {
      unsigned s = t(SEC1, SEC10, 7) + 1;
      if (s < 60) { put(SEC1, SEC10, s); return; }
      put(SEC1, SEC10, 0);
      unsigned m = t(MIN1, MIN10, 7) + 1;
      if (m < 60) { put(MIN1, MIN10, m); return; }
      put(MIN1, MIN10, 0);
      bool day_carry = false;
      if (mode24()) {
	unsigned h = t(HOUR1, HOUR10, 3) + 1;
	if (h >= 24) { h = 0; day_carry = true; }
	put(HOUR1, HOUR10, h);
      } else { 
	bool pm = (page_[0][HOUR10] & 2) != 0;
	unsigned h = t(HOUR1, HOUR10, 1) + 1;
	if (h >= 12) { h = 0; if (pm) day_carry = true; pm = !pm; }
	put(HOUR1, HOUR10, h, pm ? 2 : 0);
      }
      if (day_carry)
	AdvanceDay();
    }

    void AdvanceSecond(uint64_t n) {
      uint64_t days = n / 86400;
      if (days > 36500)
	days = 36500;
      for (uint64_t i = 0; i < days; i++)
	AdvanceDay();
      for (uint64_t i = 0, r = n % 86400; i < r; i++)
	TickSec();
    }

    uint8_t rom_bank_ = 0;
    uint8_t reg_ = 0;
    uint8_t regs_[REG_COUNT];
    uint8_t ram_[32];
    uint8_t page_[4][16];
    bool timer_on_ = true;
    bool alarm_on_ = false;
    uint32_t sub_ = 0;
  };

} // namespace

std::unique_ptr<Mapper> make_tama5(const MapperConfig &c) { return std::unique_ptr<Mapper>(new TAMA05(c)); }
