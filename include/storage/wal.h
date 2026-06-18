#pragma once

#include "storage/record.h"

#include <filesystem>
#include <fstream>
#include <vector>

namespace kv::storage {

class Wal {
public:
    explicit Wal(std::filesystem::path path);

    void open();
    void append(const Record& record);
    std::vector<Record> replay() const;
    void reset();

private:
    std::filesystem::path path_;
    std::ofstream out_;
};

}  // namespace kv::storage
