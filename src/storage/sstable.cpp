#include "storage/sstable.h"

#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace kv::storage {
namespace {

constexpr std::uint32_t sstable_magic = 0x31545353u;  // SST1

template <typename T>
void write_pod(std::ostream& out, T value) {
    out.write(reinterpret_cast<const char*>(&value), sizeof(T));
}

template <typename T>
bool read_pod(std::istream& in, T& value) {
    return static_cast<bool>(in.read(reinterpret_cast<char*>(&value), sizeof(T)));
}

bool read_record(std::istream& in, Record& record) {
    std::uint8_t type = 0;
    std::uint32_t key_size = 0;
    std::uint32_t value_size = 0;
    if (!read_pod(in, record.sequence) || !read_pod(in, type) ||
        !read_pod(in, key_size) || !read_pod(in, value_size)) {
        return false;
    }
    record.type = type == static_cast<std::uint8_t>(RecordType::Delete) ? RecordType::Delete : RecordType::Put;
    record.key.resize(key_size);
    record.value.resize(value_size);
    return static_cast<bool>(in.read(record.key.data(), key_size) && in.read(record.value.data(), value_size));
}

}  // namespace

void SSTable::write(const std::filesystem::path& path, const std::vector<Record>& records) {
    std::filesystem::create_directories(path.parent_path());
    const auto tmp = path.string() + ".tmp";
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) {
        throw std::runtime_error("failed to write SSTable: " + path.string());
    }

    write_pod(out, sstable_magic);
    write_pod(out, static_cast<std::uint64_t>(records.size()));
    for (const auto& record : records) {
        write_pod(out, record.sequence);
        write_pod(out, static_cast<std::uint8_t>(record.type));
        write_pod(out, static_cast<std::uint32_t>(record.key.size()));
        write_pod(out, static_cast<std::uint32_t>(record.value.size()));
        out.write(record.key.data(), static_cast<std::streamsize>(record.key.size()));
        out.write(record.value.data(), static_cast<std::streamsize>(record.value.size()));
    }
    out.close();

    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(path);
        std::filesystem::rename(tmp, path);
    }
}

std::vector<Record> SSTable::read_all(const std::filesystem::path& path) {
    std::vector<Record> records;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return records;
    }

    std::uint32_t magic = 0;
    std::uint64_t count = 0;
    if (!read_pod(in, magic) || magic != sstable_magic || !read_pod(in, count)) {
        return records;
    }

    records.reserve(static_cast<std::size_t>(count));
    for (std::uint64_t i = 0; i < count; ++i) {
        Record record;
        if (!read_record(in, record)) {
            break;
        }
        records.push_back(std::move(record));
    }
    return records;
}

std::optional<Record> SSTable::find(const std::filesystem::path& path, const std::string& key) {
    std::optional<Record> best;
    for (auto& record : read_all(path)) {
        if (record.key == key && (!best || record.sequence > best->sequence)) {
            best = std::move(record);
        }
    }
    return best;
}

}  // namespace kv::storage
