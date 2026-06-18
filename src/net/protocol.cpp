#include "net/protocol.h"

#include <stdexcept>
#include <utility>

namespace kv::net {
namespace {

void append_u8(std::string& out, std::uint8_t value) {
    out.push_back(static_cast<char>(value));
}

void append_u32(std::string& out, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        out.push_back(static_cast<char>((value >> shift) & 0xffu));
    }
}

void append_u64(std::string& out, std::uint64_t value) {
    for (int shift = 56; shift >= 0; shift -= 8) {
        out.push_back(static_cast<char>((value >> shift) & 0xffu));
    }
}

class Reader {
public:
    explicit Reader(const std::string& input) : input_(input) {}

    std::uint8_t u8() {
        require(1);
        return static_cast<std::uint8_t>(input_[pos_++]);
    }

    std::uint32_t u32() {
        require(4);
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            value = (value << 8u) | static_cast<unsigned char>(input_[pos_++]);
        }
        return value;
    }

    std::uint64_t u64() {
        require(8);
        std::uint64_t value = 0;
        for (int i = 0; i < 8; ++i) {
            value = (value << 8u) | static_cast<unsigned char>(input_[pos_++]);
        }
        return value;
    }

    std::string bytes() {
        const auto size = u32();
        require(size);
        std::string out = input_.substr(pos_, size);
        pos_ += size;
        return out;
    }

    void require(std::size_t size) const {
        if (input_.size() - pos_ < size) {
            throw std::runtime_error("malformed protocol payload");
        }
    }

private:
    const std::string& input_;
    std::size_t pos_{0};
};

void append_bytes(std::string& out, const std::string& bytes) {
    append_u32(out, static_cast<std::uint32_t>(bytes.size()));
    out.append(bytes);
}

void append_record(std::string& out, const storage::Record& record) {
    append_u8(out, static_cast<std::uint8_t>(record.type));
    append_u64(out, record.sequence);
    append_bytes(out, record.key);
    append_bytes(out, record.value);
}

storage::Record read_record(Reader& reader) {
    storage::Record record;
    const auto type = reader.u8();
    record.type = type == static_cast<std::uint8_t>(storage::RecordType::Delete)
        ? storage::RecordType::Delete
        : storage::RecordType::Put;
    record.sequence = reader.u64();
    record.key = reader.bytes();
    record.value = reader.bytes();
    return record;
}

}  // namespace

std::string encode_message(const Message& message) {
    std::string out;
    append_u8(out, static_cast<std::uint8_t>(message.type));
    append_u64(out, message.sequence);
    append_bytes(out, message.key);
    append_bytes(out, message.value);
    append_u32(out, static_cast<std::uint32_t>(message.records.size()));
    for (const auto& record : message.records) {
        append_record(out, record);
    }
    return out;
}

Message decode_message(const std::string& payload) {
    Reader reader(payload);
    Message message;
    message.type = static_cast<MessageType>(reader.u8());
    message.sequence = reader.u64();
    message.key = reader.bytes();
    message.value = reader.bytes();
    const auto count = reader.u32();
    message.records.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        message.records.push_back(read_record(reader));
    }
    return message;
}

Message ok(std::uint64_t sequence) {
    Message message;
    message.type = MessageType::Ok;
    message.sequence = sequence;
    return message;
}

Message error(std::string text) {
    Message message;
    message.type = MessageType::Error;
    message.value = std::move(text);
    return message;
}

Message value(std::string bytes) {
    Message message;
    message.type = MessageType::Value;
    message.value = std::move(bytes);
    return message;
}

Message not_found() {
    Message message;
    message.type = MessageType::NotFound;
    return message;
}

}  // namespace kv::net
