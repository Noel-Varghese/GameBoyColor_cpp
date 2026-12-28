#include "MBC3RTC.h"
#include "../STATE/StateStream.h"

void MBC3RTC::reset() { *this = MBC3RTC(); }

uint8_t MBC3RTC::dh() const {
  return (uint8_t)(((d_ >> 8) & 0x01) | (halt_ ? 0x40 : 0) | (carry_ ? 0x80 : 0));
}

void MBC3RTC::tick_second() {
  s_ = (uint8_t)((s_ + 1) & 0x3F);
  if (s_ != 60)
    return;
  s_ = 0;
  m_ = (uint8_t)((m_ + 1) & 0x3F);
  if (m_ != 60)
    return;
  m_ = 0;
  h_ = (uint8_t)((h_ + 1) & 0x1F);
  if (h_ != 24)
    return;
  h_ = 0;
  d_ = (uint16_t)((d_ + 1) & 0x1FF);
  if (d_ == 0)
    carry_ = true;
}

void MBC3RTC::tick(uint32_t dots) {
  if (halt_)
    return;
  sub_ += dots;
  while (sub_ >= DOTS_PER_SECOND) {
    sub_ -= DOTS_PER_SECOND;
    tick_second();
  }
}


void MBC3RTC::TickSec(uint64_t n) {
  if (halt_)
    return;
  while (n && !ValidTime()) {
    tick_second();
    --n;
  }
  if (!n)
    return;
  uint64_t total = (((uint64_t)d_ * 24 + h_) * 60 + m_) * 60 + s_ + n;
  uint64_t days = total / 86400;
  if (days >= 512)
    carry_ = true;
  d_ = (uint16_t)(days & 0x1FF);
  uint64_t rem = total % 86400;
  h_ = (uint8_t)(rem / 3600);
  m_ = (uint8_t)((rem / 60) % 60);
  s_ = (uint8_t)(rem % 60);
}

void MBC3RTC::latch() {
  lat_[0] = s_;
  lat_[1] = m_;
  lat_[2] = h_;
  lat_[3] = (uint8_t)(d_ & 0xFF);
  lat_[4] = dh();
}

uint8_t MBC3RTC::readLatched(uint8_t reg) const {
  return reg < 5 ? lat_[reg] : 0xFF;
}

void MBC3RTC::write(uint8_t reg, uint8_t val) {
  switch (reg) {
  case 0:
    s_ = val & 0x3F;
    sub_ = 0;
    break;
  case 1:
    m_ = val & 0x3F;
    break;
  case 2:
    h_ = val & 0x1F;
    break;
  case 3:
    d_ = (uint16_t)((d_ & 0x100) | val);
    break;
  case 4:
    d_ = (uint16_t)((d_ & 0x0FF) | ((val & 0x01) << 8));
    halt_ = (val & 0x40) != 0;
    carry_ = (val & 0x80) != 0;
    break;
  default:
    break;
  }
}

static void put32(uint8_t *p, uint32_t val) {
  for (int i = 0; i < 4; i++)
    p[i] = (uint8_t)(val >> (8 * i));
}

static uint32_t get32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

void MBC3RTC::writeFooter(uint8_t out[FOOTER_SIZE], uint64_t host_now) const {
  put32(out + 0, s_);
  put32(out + 4, m_);
  put32(out + 8, h_);
  put32(out + 12, d_ & 0xFF);
  put32(out + 16, dh());
  for (int i = 0; i < 5; i++)
    put32(out + 20 + 4 * i, lat_[i]);
  for (int i = 0; i < 8; i++)
    out[40 + i] = (uint8_t)(host_now >> (8 * i));
}

bool MBC3RTC::readFooter(const uint8_t *p, size_t len, uint64_t host_now) {
  uint64_t stamp = 0;
  if (len == FOOTER_SIZE || len == FOOTER_SIZE_32) {
    s_ = (uint8_t)(get32(p + 0) & 0x3F);
    m_ = (uint8_t)(get32(p + 4) & 0x3F);
    h_ = (uint8_t)(get32(p + 8) & 0x1F);
    uint32_t dl = get32(p + 12) & 0xFF, dh_ = get32(p + 16);
    d_ = (uint16_t)(dl | ((dh_ & 1) << 8));
    halt_ = (dh_ & 0x40) != 0;
    carry_ = (dh_ & 0x80) != 0;
    lat_[0] = (uint8_t)(get32(p + 20) & 0x3F);
    lat_[1] = (uint8_t)(get32(p + 24) & 0x3F);
    lat_[2] = (uint8_t)(get32(p + 28) & 0x1F);
    lat_[3] = (uint8_t)(get32(p + 32) & 0xFF);
    lat_[4] = (uint8_t)(get32(p + 36) & 0xC1);
    if (len == FOOTER_SIZE) {
      for (int i = 0; i < 8; i++)
        stamp |= (uint64_t)p[40 + i] << (8 * i);
    } else {
      stamp = get32(p + 40);
    }
  } else if (len == LEGACY_FOOTER_SIZE) {
    uint64_t total = 0;
    for (int i = 0; i < 8; i++) {
      total |= (uint64_t)p[i] << (8 * i);
      stamp |= (uint64_t)p[8 + i] << (8 * i);
    }
    halt_ = (p[16] & 0x01) != 0;
    carry_ = (p[16] & 0x02) != 0;
    uint64_t days = total / 86400;
    if (days >= 512)
      carry_ = true;
    d_ = (uint16_t)(days & 0x1FF);
    uint64_t rem = total % 86400;
    h_ = (uint8_t)(rem / 3600);
    m_ = (uint8_t)((rem / 60) % 60);
    s_ = (uint8_t)(rem % 60);
    latch(); 
  } else {
    return false;
  }
  sub_ = 0;
  if (!halt_ && host_now > stamp)
    TickSec(host_now - stamp);
  return true;
}

void MBC3RTC::state(StateStream &s) {
  s.io(s_);
  s.io(m_);
  s.io(h_);
  s.io(d_, 0, 511);
  s.io(halt_);
  s.io(carry_);
  s.io(sub_, 0, DOTS_PER_SECOND - 1);
  s.io(lat_);
}
