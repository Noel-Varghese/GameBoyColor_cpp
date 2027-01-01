#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace archive {
bool is_archive(const std::string &path);
bool has_rom(const std::string &path);
bool extract(const std::string &path, std::vector<uint8_t> &out, std::string &error);
std::string problem(const std::string &path);
}
