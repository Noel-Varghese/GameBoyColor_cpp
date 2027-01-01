#include "Archive.h"
#include "Inflate.h"
#include "../../third_party/lzma/7z.h"
#include "../../third_party/lzma/7zCrc.h"
#include "../Cartridge/Cartridge.h"
#include "../STATE/CRC32.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>

namespace archive {
namespace {
constexpr uint64_t kSmallestRom = 0x150;
constexpr size_t kMostMemory = 64u * 1024 * 1024;
constexpr size_t kLargestZipList = 4u * 1024 * 1024;

const char *const kDamaged = "the archive is damaged";
const char *const kNoGame = "there is no .gb or .gbc game inside";
const char *const kBadSize = "the game inside is not a Game Boy ROM size";
const char *const kTooBig = "the archive is too big";
const char *const kUnreadable = "it has a password or a compression this app can't read";

std::string lower(std::string text) {
  for (char &c : text)
    c = (char)std::tolower((unsigned char)c);
  return text;
}

std::string extension(const std::string &path) {
  const size_t dot = path.find_last_of('.');
  const size_t slash = path.find_last_of("/\\");
  if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
    return "";
  return lower(path.substr(dot));
}

bool rom_name(const std::string &name) {
  const std::string all = lower(name);
  const size_t slash = all.find_last_of("/\\");
  const std::string base = slash == std::string::npos ? all : all.substr(slash + 1);
  if (all.compare(0, 9, "__macosx/") == 0 || base.compare(0, 2, "._") == 0)
    return false;
  const std::string kind = extension(base);
  return kind == ".gb" || kind == ".gbc";
}

uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }

bool read_at(std::ifstream &in, uint64_t at, void *to, size_t n) {
  in.clear();
  in.seekg((std::streamoff)at);
  return in && in.read(static_cast<char *>(to), (std::streamsize)n);
}

struct ZipEntry {
  std::string key;
  uint32_t flags = 0, method = 0, crc = 0, packed = 0, size = 0;
  uint64_t offset = 0;
};

bool zip_find(std::ifstream &in, uint64_t length, ZipEntry &best, std::string &error) {
  error = kDamaged;
  if (length < 22)
    return false;
  const size_t tail = (size_t)std::min<uint64_t>(length, 22 + 0xFFFF);
  std::vector<uint8_t> end(tail);
  if (!read_at(in, length - tail, end.data(), tail))
    return false;
  size_t at = tail - 22;
  while (le32(&end[at]) != 0x06054b50 || at + 22 + le16(&end[at + 20]) > tail) {
    if (at == 0)
      return false;
    at--;
  }
  const uint32_t count = le16(&end[at + 10]);
  const uint32_t dir_size = le32(&end[at + 12]);
  const uint32_t dir_offset = le32(&end[at + 16]);
  const uint64_t record = length - tail + at;
  if (dir_size > record || dir_size > kLargestZipList)
    return false;
  const uint64_t dir_start = record - dir_size;
  if (dir_offset > dir_start)
    return false;
  const uint64_t shift = dir_start - dir_offset;
  std::vector<uint8_t> dir(dir_size);
  if (dir_size && !read_at(in, dir_start, dir.data(), dir_size))
    return false;
  bool found = false;
  size_t p = 0;
  for (uint32_t i = 0; i < count; i++) {
    if (p + 46 > dir.size() || le32(&dir[p]) != 0x02014b50)
      return false;
    const size_t name_size = le16(&dir[p + 28]);
    const size_t whole = 46 + name_size + le16(&dir[p + 30]) + le16(&dir[p + 32]);
    if (p + whole > dir.size())
      return false;
    const std::string name(reinterpret_cast<const char *>(dir.data()) + p + 46, name_size);
    if (rom_name(name) && (!found || lower(name) < best.key)) {
      best.key = lower(name);
      best.flags = le16(&dir[p + 8]);
      best.method = le16(&dir[p + 10]);
      best.crc = le32(&dir[p + 16]);
      best.packed = le32(&dir[p + 20]);
      best.size = le32(&dir[p + 24]);
      best.offset = le32(&dir[p + 42]) + shift;
      found = true;
    }
    p += whole;
  }
  error = found ? "" : kNoGame;
  return found;
}

bool zip_read(std::ifstream &in, uint64_t length, const ZipEntry &entry, std::vector<uint8_t> &out,
              std::string &error) {
  if ((entry.flags & 1) || (entry.method != 0 && entry.method != 8)) {
    error = kUnreadable;
    return false;
  }
  if (entry.size < kSmallestRom || entry.size > (uint32_t)MAX_CART_SIZE) {
    error = kBadSize;
    return false;
  }
  error = kDamaged;
  uint8_t head[30];
  if (!read_at(in, entry.offset, head, sizeof(head)) || le32(head) != 0x04034b50)
    return false;
  const uint64_t start = entry.offset + sizeof(head) + le16(head + 26) + le16(head + 28);
  if (start > length || entry.packed > length - start || entry.packed > 2u * MAX_CART_SIZE)
    return false;
  std::vector<uint8_t> packed(entry.packed);
  if (!entry.packed || !read_at(in, start, packed.data(), packed.size()))
    return false;
  if (entry.method == 0) {
    if (entry.packed != entry.size)
      return false;
    out = std::move(packed);
  } else {
    out.assign(entry.size, 0);
    if (!inflate(packed.data(), packed.size(), out.data(), out.size()))
      return false;
  }
  if (crc32_of(out.data(), out.size()) != entry.crc)
    return false;
  error.clear();
  return true;
}

struct FileStream {
  ISeekInStream vt;
  std::ifstream *in;
};

SRes stream_read(ISeekInStreamPtr p, void *buffer, size_t *size) {
  std::ifstream &in = *reinterpret_cast<const FileStream *>(p)->in;
  in.clear();
  in.read(static_cast<char *>(buffer), (std::streamsize)*size);
  *size = (size_t)in.gcount();
  return in.bad() ? SZ_ERROR_READ : SZ_OK;
}

SRes stream_seek(ISeekInStreamPtr p, Int64 *position, ESzSeek origin) {
  std::ifstream &in = *reinterpret_cast<const FileStream *>(p)->in;
  in.clear();
  in.seekg((std::streamoff)*position, origin == SZ_SEEK_SET   ? std::ios::beg
                                      : origin == SZ_SEEK_CUR ? std::ios::cur
                                                              : std::ios::end);
  const std::streamoff now = in.tellg();
  if (now < 0)
    return SZ_ERROR_READ;
  *position = (Int64)now;
  return SZ_OK;
}

void *limited_alloc(ISzAllocPtr, size_t size) {
  return size == 0 || size > kMostMemory ? nullptr : std::malloc(size);
}

void limited_free(ISzAllocPtr, void *address) { std::free(address); }

const ISzAlloc kAlloc = {limited_alloc, limited_free};

const char *reason(SRes result) {
  if (result == SZ_ERROR_MEM)
    return kTooBig;
  return result == SZ_ERROR_UNSUPPORTED ? kUnreadable : kDamaged;
}

bool seven_zip(std::ifstream &in, std::vector<uint8_t> *out, std::string &error) {
  static const bool ready = (CrcGenerateTable(), true);
  (void)ready;
  FileStream stream{{stream_read, stream_seek}, &in};
  std::vector<Byte> buffer(1u << 16);
  CLookToRead2 look;
  LookToRead2_CreateVTable(&look, False);
  look.buf = buffer.data();
  look.bufSize = buffer.size();
  look.realStream = &stream.vt;
  LookToRead2_INIT(&look)
  CSzArEx db;
  SzArEx_Init(&db);
  SRes result = SzArEx_Open(&db, &look.vt, &kAlloc, &kAlloc);
  bool ok = false;
  if (result != SZ_OK) {
    error = reason(result);
  } else {
    bool found = false;
    UInt32 best = 0;
    std::string best_key;
    for (UInt32 i = 0; i < db.NumFiles; i++) {
      if (SzArEx_IsDir(&db, i))
        continue;
      const size_t size = SzArEx_GetFileNameUtf16(&db, i, nullptr);
      if (size == 0 || size > 4096)
        continue;
      std::vector<UInt16> wide(size);
      SzArEx_GetFileNameUtf16(&db, i, wide.data());
      std::string name;
      for (size_t k = 0; k + 1 < size; k++)
        name += wide[k] < 128 ? (char)wide[k] : '?';
      if (rom_name(name) && (!found || lower(name) < best_key)) {
        found = true;
        best = i;
        best_key = lower(name);
      }
    }
    if (!found) {
      error = kNoGame;
    } else if (!out) {
      ok = true;
    } else {
      const UInt64 size = SzArEx_GetFileSize(&db, best);
      if (size < kSmallestRom || size > (UInt64)MAX_CART_SIZE) {
        error = kBadSize;
      } else {
        UInt32 block = 0xFFFFFFFF;
        Byte *unpacked = nullptr;
        size_t unpacked_size = 0, offset = 0, got = 0;
        result = SzArEx_Extract(&db, &look.vt, best, &block, &unpacked, &unpacked_size, &offset, &got,
                                &kAlloc, &kAlloc);
        if (result == SZ_OK && unpacked && got == size) {
          out->assign(unpacked + offset, unpacked + offset + got);
          ok = true;
        } else {
          error = reason(result);
        }
        ISzAlloc_Free(&kAlloc, unpacked);
      }
    }
  }
  SzArEx_Free(&db, &kAlloc);
  return ok;
}

bool read_archive(const std::string &path, std::vector<uint8_t> *out, std::string &error) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) {
    error = "the file can't be opened";
    return false;
  }
  const std::streamoff length = in.tellg();
  if (length <= 0) {
    error = kDamaged;
    return false;
  }
  if (extension(path) == ".7z") {
    in.seekg(0);
    return seven_zip(in, out, error);
  }
  ZipEntry entry;
  if (!zip_find(in, (uint64_t)length, entry, error))
    return false;
  return !out || zip_read(in, (uint64_t)length, entry, *out, error);
}
}

bool is_archive(const std::string &path) {
  const std::string kind = extension(path);
  return kind == ".zip" || kind == ".7z";
}

bool has_rom(const std::string &path) {
  std::string error;
  return read_archive(path, nullptr, error);
}

bool extract(const std::string &path, std::vector<uint8_t> &out, std::string &error) {
  return read_archive(path, &out, error);
}

std::string problem(const std::string &path) {
  std::vector<uint8_t> data;
  std::string error;
  if (!is_archive(path) || extract(path, data, error))
    return "";
  return error;
}
}
