#include "storage/wal.h"

#include "common/codec.h"

#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace kv::storage {
namespace {

constexpr std::uint32_t wal_magic = 0x314c4157u;  // WAL1

template <typename T>
void append_pod(std::string& buffer, T value) {
    const auto* bytes = reinterpret_cast<const char*>(&value);
    buffer.append(bytes, sizeof(T));
}

template <typename T>
bool read_pod(std::istream& in, T& value) {
    return static_cast<bool>(in.read(reinterpret_cast<char*>(&value), sizeof(T)));
}

std::string checksum_payload(const Record& record) {
    std::string payload;
    append_pod(payload, record.sequence);
    append_pod(payload, static_cast<std::uint8_t>(record.type));
    const auto key_size = static_cast<std::uint32_t>(record.key.size());
    const auto value_size = static_cast<std::uint32_t>(record.value.size());
    append_pod(payload, key_size);
    append_pod(payload, value_size);
    payload.append(record.key);
    payload.append(record.value);
    return payload;
}

}  // namespace

Wal::Wal(std::filesystem::path path) : path_(std::move(path)) {}

void Wal::open() {
    std::filesystem::create_directories(path_.parent_path());
    out_.open(path_, std::ios::binary | std::ios::app);
    if (!out_) {
        throw std::runtime_error("failed to open WAL: " + path_.string());
    }
}

void Wal::append(const Record& record) {
    if (!out_.is_open()) {
        open();
    }
    const auto payload = checksum_payload(record);
    const auto checksum = common::crc32(payload);
    out_.write(reinterpret_cast<const char*>(&wal_magic), sizeof(wal_magic));
    out_.write(payload.data(), static_cast<std::streamsize>(payload.size()));
    out_.write(reinterpret_cast<const char*>(&checksum), sizeof(checksum));
    out_.flush();
}

std::vector<Record> Wal::replay() const {
    std::vector<Record> records;
    std::ifstream in(path_, std::ios::binary);
    if (!in) {
        return records;
    }

    while (true) {
        std::uint32_t magic = 0;
        if (!read_pod(in, magic)) {
            break;
        }
        if (magic != wal_magic) {
            std::cerr << "WAL replay stopped at corrupt magic in " << path_ << '\n';
            break;
        }

        Record record;
        std::uint8_t type = 0;
        std::uint32_t key_size = 0;
        std::uint32_t value_size = 0;
        if (!read_pod(in, record.sequence) || !read_pod(in, type) ||
            !read_pod(in, key_size) || !read_pod(in, value_size)) {
            break;
        }
        if (key_size > 16 * 1024 * 1024 || value_size > 64 * 1024 * 1024) {
            std::cerr << "WAL replay stopped at unreasonable record size in " << path_ << '\n';
            break;
        }
        record.type = type == static_cast<std::uint8_t>(RecordType::Delete) ? RecordType::Delete : RecordType::Put;
        record.key.resize(key_size);
        record.value.resize(value_size);
        if (!in.read(record.key.data(), key_size) || !in.read(record.value.data(), value_size)) {
            break;
        }
        std::uint32_t stored_checksum = 0;
        if (!read_pod(in, stored_checksum)) {
            break;
        }
        if (stored_checksum != common::crc32(checksum_payload(record))) {
            std::cerr << "WAL replay stopped at checksum mismatch in " << path_ << '\n';
            break;
        }
        records.push_back(std::move(record));
    }
    return records;
}

void Wal::reset() {
    if (out_.is_open()) {
        out_.close();
    }
    std::ofstream trunc(path_, std::ios::binary | std::ios::trunc);
    if (!trunc) {
        throw std::runtime_error("failed to reset WAL: " + path_.string());
    }
    trunc.close();
    open();
}

}  // namespace kv::storage
