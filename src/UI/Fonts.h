#pragma once
#include <string>
#include <vector>

struct FontEntry {
  std::string id;
  std::string name;
  std::string path;
};

std::vector<FontEntry> Fonts_list();
bool Fonts_add(const std::string &file, std::string &id, std::string &message);
bool Fonts_use(const std::string &id, float pixels);
