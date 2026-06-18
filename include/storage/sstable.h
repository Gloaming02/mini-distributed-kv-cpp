#pragma once

#include "storage/record.h"

#include <filesystem>
#include <optional>
#include <vector>

namespace kv::storage {

class SSTable {
public:
    static void write(const std::filesystem::path& path, const std::vector<Record>& records);
    static std::vector<Record> read_all(const std::filesystem::path& path);
    static std::optional<Record> find(const std::filesystem::path& path, const std::string& key);
};

}  // namespace kv::storage
