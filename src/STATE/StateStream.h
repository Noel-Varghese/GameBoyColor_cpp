#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

/*
  One object that both writes and reads emulator state.
  Every module lists its fields exactly once in its *_state() function, so
  saving and loading can never drift apart.

  Integers are stored little-endian with no padding. While loading, any short
  read or out-of-range value marks the stream as failed; the caller then rolls
  the machine back (see savestate::restore).
*/

class StateStream {
private:
  static bool littleEndian() {
    const uint16_t probe = 1;
    uint8_t first;
    std::memcpy(&first, &probe, 1);
    return first == 1;
  }

  template <class T> void block(T *p, size_t n) {
    if constexpr (std::is_integral<T>::value && !std::is_same<T, bool>::value) {
      if (sizeof(T) == 1 || littleEndian()) {
        raw(p, n * sizeof(T));
        return;
      }
    }
    for (size_t i = 0; i < n; i++)
      io(p[i]);
  }

  const std::vector<uint8_t> *src_ = nullptr;
  std::vector<uint8_t> out_;
  size_t pos_ = 0;
  bool ok_ = true;
  
public:
  StateStream() = default;
  explicit StateStream(const std::vector<uint8_t> &source) : src_(&source) {}

  bool loading() const { return src_ != nullptr; }
  bool ok() const { return ok_; }
  void fail() { ok_ = false; }
  bool atEnd() const { return src_ && pos_ == src_->size(); }
  void reserve(size_t n) { out_.reserve(n); }
  std::vector<uint8_t> take() { return std::move(out_); }

  void raw(void *data, size_t n) {
    uint8_t *p = static_cast<uint8_t *>(data);
    if(!loading()) {
      out_.insert(out_.end(), p, p + n);
      return;
    }
    if (!ok_ || n > src_->size() - pos_) {
      ok_ = false;
      return;
    }
    std::memcpy(p, src_->data() + pos_, n);
    pos_ += n;
  }

  template <class T> void io(T &v) {
    static_assert(std::is_integral<T>::value, "io() takes integers, bool or float");
    using U = typename std::make_unsigned<T>::type;
    uint8_t b[sizeof(T)];
    U u = static_cast<U>(v);
    for (size_t i = 0; i < sizeof(T); i++)
      b[i] = static_cast<uint8_t>(u >> (8 * i));
    raw(b, sizeof(T));
    if (!loading() || !ok_)
      return;
    u = 0;
    for (size_t i = 0; i < sizeof(T); i++)
      u = static_cast<U>(u | (static_cast<U>(b[i]) << (8 * i)));
    v = static_cast<T>(u);
  }

  void io(bool &v) {
    uint8_t b = v ? 1 : 0;
    io(b);
    if (!loading() || !ok_)
      return;
    if (b > 1)
      ok_ = false;
    else
      v = b != 0;
  }

  void io(float &v) {
    uint32_t u;
    std::memcpy(&u, &v, sizeof(u));
    io(u);
    if (loading() && ok_)
      std::memcpy(&v, &u, sizeof(v));
  }

  template <class T> void io(T &v, int64_t lo, int64_t hi) {
    io(v);
    if (loading() && ok_ && (static_cast<int64_t>(v) < lo || static_cast<int64_t>(v) > hi))
      ok_ = false;
  }

  template <class E> void ioEnum(E &e, E last) {
    uint8_t v = static_cast<uint8_t>(e);
    io(v, 0, static_cast<int64_t>(last));
    if (loading() && ok_)
      e = static_cast<E>(v);
  }

  template <class T, size_t N> void io(T (&a)[N]) { block(a, N); }
  template <class T, size_t N> void io(std::array<T, N> &a) {
    block(a.data(), N);
  }

  void io(std::vector<uint8_t> &v) {
    uint32_t n = static_cast<uint32_t>(v.size());
    io(n);
    if (loading() && n != v.size())
      ok_ = false;
    if (ok_ && !v.empty())
      raw(v.data(), v.size());
  }

  void section(const char *tag) {
    char t[4];
    std::memcpy(t, tag, 4);
    raw(t, 4);
    if (loading() && ok_ && std::memcmp(t, tag, 4) != 0)
      ok_ = false;
  }
  
};

