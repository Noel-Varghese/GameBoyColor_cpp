#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

class SaveStore {
public:
  struct Paths {
    std::string sav;
    std::string states;
  };

  struct File {
    std::filesystem::path path;
    std::string name;
    std::string game;
    uintmax_t size = 0;
  };

  explicit SaveStore(std::filesystem::path root);

  static uint64_t hash_rom(const std::string &rom);

  bool open(const std::string &rom, int slot, Paths &out);
  void remember_size(const std::string &sav, size_t bytes);

  std::vector<File> saves() const;
  std::vector<File> backups() const;

  bool import(const std::filesystem::path &sav, const std::filesystem::path &from, std::string &message);
  bool export_to(const std::filesystem::path &sav, std::filesystem::path to, std::string &message) const;
  bool rename(const std::filesystem::path &sav, std::string name, std::string &message);
  bool remove(const std::filesystem::path &sav, std::string &message);
  bool restore(const std::filesystem::path &backup, std::string &message);
  bool erase_backup(const std::filesystem::path &backup, std::string &message);

  std::filesystem::path restore_target(const std::filesystem::path &backup) const;
  std::filesystem::path before_load_path(const std::string &states) const;
  std::filesystem::path sav_dir() const { return root_ / "SAV"; }
  std::filesystem::path backup_dir() const { return root_ / "SAV" / "BCK"; }
  std::filesystem::path state_dir() const { return root_ / "STATES"; }

private:
  struct Game {
    uint64_t hash = 0;
    int slot = 1;
    size_t size = 0;
    std::string sav;
    std::string state;
    std::string rom;
  };

  const Game *by_sav(const std::string &file) const;
  const Game *by_state(const std::string &name) const;
  bool backup(const std::filesystem::path &sav, std::string &message) const;
  void bring_old_files(const std::string &rom, const Game &game) const;
  void load_index();
  void write_index() const;

  std::filesystem::path root_;
  std::vector<Game> games_;
};
