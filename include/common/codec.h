#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kv::common {

std::string hex_encode(const std::string& input);
std::string hex_decode(const std::string& input);
std::vector<std::string> split(const std::string& line, char delimiter);
std::string trim_crlf(std::string line);
std::uint32_t crc32(std::string_view input);

}  // namespace kv::common
