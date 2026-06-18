#pragma once

#include <cstdint>
#include <string>

namespace kv::storage {

enum class RecordType : std::uint8_t {
    Put = 1,
    Delete = 2,
};

struct Record {
    RecordType type{RecordType::Put};
    std::string key;
    std::string value;
    std::uint64_t sequence{0};
};

}  // namespace kv::storage
