#pragma once

#include "storage/record.h"

#include <cstdint>
#include <string>
#include <vector>

namespace kv::net {

enum class MessageType : std::uint8_t {
    Ping = 1,
    Get = 2,
    Put = 3,
    Delete = 4,
    Replicate = 5,
    Catchup = 6,
    Compact = 7,
    Ok = 100,
    Value = 101,
    NotFound = 102,
    Error = 103,
    Records = 104,
};

struct Message {
    MessageType type{MessageType::Ping};
    std::uint64_t sequence{0};
    std::string key;
    std::string value;
    std::vector<storage::Record> records;
};

std::string encode_message(const Message& message);
Message decode_message(const std::string& payload);

Message ok(std::uint64_t sequence = 0);
Message error(std::string text);
Message value(std::string bytes);
Message not_found();

}  // namespace kv::net
