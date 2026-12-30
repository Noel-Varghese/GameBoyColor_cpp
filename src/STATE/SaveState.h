#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct GameBoyColor;

/*
  Save state slots.

  A snapshot is every emulated component written through StateStream. A slot file
  wraps a snapshot with what is needed to list it and to refuse it safely:

    "GBCSTATE" | version | time | ROM identity | console model | title |
    thumbnail | snapshot size | snapshot | CRC-32 of everything before it
*/

namespace savestate {
  
constexpr int kSlotCount = 10;
constexpr int kThumbW = 160, kThumbH = 144;
constexpr uint32_t kFormatVersion = 3;

std::vector<uint8_t> capture(GameBoyColor &gb, size_t sizeHint = 0);
bool restore(GameBoyColor &gb, const std::vector<uint8_t> &snapshot);
enum class SlotStatus { Empty, Ready, Incompatible, Damaged };

struct SlotInfo {
  int slot = 0;
  SlotStatus status = SlotStatus::Empty;
  std::string title;
  std::string problem;
  int64_t time = 0;
  std::vector<uint32_t> thumbnail;
};

 std::string slotPath(const std::string &romPath, int slot); 
SlotInfo inspect(GameBoyColor &gb, const std::string &romPath, int slot);
bool save(GameBoyColor &gb, const std::string &romPath, int slot, const uint32_t *frame, std::string &error);
bool load(GameBoyColor &gb, const std::string &romPath, int slot, std::string &error);
bool erase(const std::string &romPath, int slot, std::string &error);

 } // namespace savestate

