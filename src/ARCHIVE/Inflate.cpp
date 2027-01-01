#include "Inflate.h"
#include <cstring>

namespace archive {
namespace {
const uint16_t kLengthBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                  31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const uint8_t kLengthExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                  2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16_t kDistanceBase[30] = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                    33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                    1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const uint8_t kDistanceExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                    6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

struct Bits {
  const uint8_t *in;
  size_t size;
  size_t pos = 0;
  uint32_t held = 0;
  int count = 0;
  bool bad = false;

  uint32_t take(int need) {
    while (count < need) {
      if (pos >= size) {
        bad = true;
        return 0;
      }
      held |= (uint32_t)in[pos++] << count;
      count += 8;
    }
    const uint32_t value = held & ((1u << need) - 1);
    held >>= need;
    count -= need;
    return value;
  }
};

struct Codes {
  uint16_t count[16];
  uint16_t symbol[288];
};

bool build(Codes &codes, const uint8_t *length, int n) {
  for (uint16_t &c : codes.count)
    c = 0;
  for (int i = 0; i < n; i++)
    codes.count[length[i]]++;
  int left = 1;
  for (int i = 1; i < 16; i++) {
    left = left * 2 - codes.count[i];
    if (left < 0)
      return false;
  }
  uint16_t next[16];
  next[1] = 0;
  for (int i = 1; i < 15; i++)
    next[i + 1] = (uint16_t)(next[i] + codes.count[i]);
  for (int i = 0; i < n; i++)
    if (length[i])
      codes.symbol[next[length[i]]++] = (uint16_t)i;
  return true;
}

int decode(Bits &bits, const Codes &codes) {
  int code = 0, first = 0, index = 0;
  for (int length = 1; length < 16; length++) {
    code |= (int)bits.take(1);
    if (bits.bad)
      return -1;
    const int count = codes.count[length];
    if (code - first < count)
      return codes.symbol[index + code - first];
    index += count;
    first = (first + count) * 2;
    code *= 2;
  }
  return -1;
}

void fixed_codes(Codes &literals, Codes &distances) {
  uint8_t length[288];
  for (int i = 0; i < 288; i++)
    length[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
  build(literals, length, 288);
  for (int i = 0; i < 30; i++)
    length[i] = 5;
  build(distances, length, 30);
}

bool dynamic_codes(Bits &bits, Codes &literals, Codes &distances) {
  static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
  const int literal_count = (int)bits.take(5) + 257;
  const int distance_count = (int)bits.take(5) + 1;
  const int code_count = (int)bits.take(4) + 4;
  if (literal_count > 286 || distance_count > 30)
    return false;
  uint8_t length[320] = {};
  for (int i = 0; i < code_count; i++)
    length[order[i]] = (uint8_t)bits.take(3);
  Codes lengths;
  if (!build(lengths, length, 19))
    return false;
  const int total = literal_count + distance_count;
  for (int i = 0; i < total;) {
    const int symbol = decode(bits, lengths);
    if (symbol < 0)
      return false;
    if (symbol < 16) {
      length[i++] = (uint8_t)symbol;
      continue;
    }
    uint8_t value = 0;
    int repeat = 0;
    if (symbol == 16) {
      if (!i)
        return false;
      value = length[i - 1];
      repeat = 3 + (int)bits.take(2);
    } else if (symbol == 17) {
      repeat = 3 + (int)bits.take(3);
    } else {
      repeat = 11 + (int)bits.take(7);
    }
    if (i + repeat > total)
      return false;
    while (repeat--)
      length[i++] = value;
  }
  if (bits.bad || !length[256])
    return false;
  return build(literals, length, literal_count) && build(distances, length + literal_count, distance_count);
}

bool block(Bits &bits, const Codes &literals, const Codes &distances, uint8_t *out, size_t size, size_t &at) {
  for (;;) {
    int symbol = decode(bits, literals);
    if (symbol < 0)
      return false;
    if (symbol == 256)
      return true;
    if (symbol < 256) {
      if (at >= size)
        return false;
      out[at++] = (uint8_t)symbol;
      continue;
    }
    symbol -= 257;
    if (symbol >= 29)
      return false;
    const size_t length = kLengthBase[symbol] + bits.take(kLengthExtra[symbol]);
    const int far = decode(bits, distances);
    if (far < 0 || far >= 30)
      return false;
    const size_t back = kDistanceBase[far] + bits.take(kDistanceExtra[far]);
    if (bits.bad || back > at || length > size - at)
      return false;
    for (size_t i = 0; i < length; i++, at++)
      out[at] = out[at - back];
  }
}
}

bool inflate(const uint8_t *in, size_t in_size, uint8_t *out, size_t out_size) {
  Bits bits{in, in_size};
  size_t at = 0;
  for (;;) {
    const bool last = bits.take(1) != 0;
    const uint32_t type = bits.take(2);
    if (bits.bad || type == 3)
      return false;
    if (type == 0) {
      bits.held = 0;
      bits.count = 0;
      if (bits.size - bits.pos < 4)
        return false;
      const uint8_t *head = bits.in + bits.pos;
      const size_t n = (size_t)(head[0] | head[1] << 8);
      if ((size_t)(head[2] | head[3] << 8) != (n ^ 0xFFFF))
        return false;
      bits.pos += 4;
      if (n > bits.size - bits.pos || n > out_size - at)
        return false;
      if (n)
        std::memcpy(out + at, bits.in + bits.pos, n);
      bits.pos += n;
      at += n;
    } else {
      Codes literals, distances;
      if (type == 1)
        fixed_codes(literals, distances);
      else if (!dynamic_codes(bits, literals, distances))
        return false;
      if (!block(bits, literals, distances, out, out_size, at))
        return false;
    }
    if (last)
      return at == out_size;
  }
}
}
