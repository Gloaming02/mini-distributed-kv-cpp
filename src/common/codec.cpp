#include "common/codec.h"

#include <cctype>
#include <cstdint>
#include <stdexcept>

namespace kv::common {
namespace {

int from_hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    throw std::invalid_argument("invalid hex digit");
}

}  // namespace

std::string hex_encode(const std::string& input) {
    static constexpr char alphabet[] = "0123456789abcdef";
    std::string out;
    out.reserve(input.size() * 2);
    for (unsigned char c : input) {
        out.push_back(alphabet[c >> 4]);
        out.push_back(alphabet[c & 0x0f]);
    }
    return out;
}

std::string hex_decode(const std::string& input) {
    if (input.size() % 2 != 0) {
        throw std::invalid_argument("hex input must have even length");
    }
    std::string out;
    out.reserve(input.size() / 2);
    for (std::size_t i = 0; i < input.size(); i += 2) {
        int high = from_hex(input[i]);
        int low = from_hex(input[i + 1]);
        out.push_back(static_cast<char>((high << 4) | low));
    }
    return out;
}

std::vector<std::string> split(const std::string& line, char delimiter) {
    std::vector<std::string> parts;
    std::string current;
    for (char c : line) {
        if (c == delimiter) {
            parts.push_back(current);
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    parts.push_back(current);
    return parts;
}

std::string trim_crlf(std::string line) {
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) {
        line.pop_back();
    }
    return line;
}

std::uint32_t crc32(std::string_view input) {
    std::uint32_t crc = 0xffffffffu;
    for (unsigned char byte : input) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) {
            const auto mask = static_cast<std::uint32_t>(-(crc & 1u));
            crc = (crc >> 1u) ^ (0xedb88320u & mask);
        }
    }
    return ~crc;
}

}  // namespace kv::common
