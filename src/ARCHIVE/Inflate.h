#pragma once
#include <cstddef>
#include <cstdint>

namespace archive {
bool inflate(const uint8_t *in, size_t in_size, uint8_t *out, size_t out_size);
}
