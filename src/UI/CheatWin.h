#pragma once
#include <cstdint>
#include <string>

class CheatManager;
struct Cheat;

class CheatWindow {
public:
  void toggle() { open_ = !open_; }
  bool isOpen() const { return open_; }
  bool HasFocus() const { return focused_; }
  void draw(CheatManager &cheats, const std::string &game);

private:
  void drawHeader(CheatManager &cheats, const std::string &game);
  void drawList(CheatManager &cheats, float height);
  void drawEditor(CheatManager &cheats);
  void drawDeleteConfirm(CheatManager &cheats);
  void startEdit(const Cheat &cheat);
  void resetForm();
  void commit(const CheatManager &cheats, const char *done);

  bool open_ = false;
  bool focused_ = false;
  bool focusCode_ = false;
  bool askDel_ = false;
  bool statusBad_ = false;
  uint32_t editing_ = 0;
  uint32_t deleting_ = 0;
  char code_[32] = {};
  char desc_[96] = {};
  std::string status_;
  std::string file_;
};
