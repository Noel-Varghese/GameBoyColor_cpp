#pragma once

#include <cstddef>
#include <cstdint>

class StateStream;

class MBC3RTC {
 public:
   static constexpr uint32_t DOTS_PER_SECOND = 4194304;
   static constexpr size_t FOOTER_SIZE = 48;
   static constexpr size_t FOOTER_SIZE_32 = 44;
   static constexpr size_t LEGACY_FOOTER_SIZE = 17;

   void reset();
   void tick(uint32_t dots);
   void TickSec(uint64_t n);
   void latch();
   void state(StateStream &s);
   uint8_t readLatched(uint8_t reg) const;
   void write(uint8_t reg, uint8_t val);
   bool halted() const { return halt_; }
   void writeFooter(uint8_t out[FOOTER_SIZE], uint64_t HostNow) const;
   bool readFooter(const uint8_t *p, size_t len, uint64_t HostNow);

   uint8_t sec() const { return s_; }
   uint8_t min() const { return m_; }
   uint8_t hour() const { return h_; }
   uint16_t day() const { return d_; }
   bool carry() const { return carry_; }

 private:
   uint8_t s_ = 0, m_ = 0, h_ = 0;
   uint16_t d_ = 0;
   bool halt_ = false;
   bool carry_ = false;
   uint32_t sub_ = 0;
   uint8_t lat_[5] = {0, 0, 0, 0, 0};

   void tick_second();
   bool ValidTime() const { return s_ < 60 && m_ < 60 && h_ < 24; }
   uint8_t dh() const;
};
