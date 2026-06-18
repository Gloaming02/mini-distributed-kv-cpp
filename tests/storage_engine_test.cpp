#include "storage/storage_engine.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {

std::filesystem::path temp_path(const std::string& name) {
    auto path = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove_all(path);
    return path;
}

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

}  // namespace

int main() {
    {
        const auto dir = temp_path("mini_kv_storage_engine_test_recovery");
        kv::storage::StorageOptions options;
        options.data_dir = dir;
        options.memtable_flush_threshold = 2;
        options.background_compaction = false;

        {
            kv::storage::StorageEngine engine(options);
            engine.open();

            engine.put("alpha", "1");
            engine.put("beta", "two words");
            require(engine.get("alpha").value() == "1", "alpha initial read failed");
            require(engine.get("beta").value() == "two words", "beta initial read failed");

            engine.put("alpha", "2");
            engine.erase("beta");
            require(engine.get("alpha").value() == "2", "alpha update read failed");
            require(!engine.get("beta").has_value(), "deleted beta was visible");
            require(engine.sstable_count() >= 1, "flush did not create an SSTable");

            engine.put("gamma", "wal-only");
        }

        {
            kv::storage::StorageEngine recovered(options);
            recovered.open();
            require(recovered.get("alpha").value() == "2", "recovered alpha mismatch");
            require(!recovered.get("beta").has_value(), "recovered deleted beta was visible");
            require(recovered.get("gamma").value() == "wal-only", "WAL-only gamma was not recovered");

            recovered.compact();
            require(recovered.sstable_count() == 1, "compaction did not produce one SSTable");
            require(recovered.get("alpha").value() == "2", "alpha changed after compaction");
            require(!recovered.get("beta").has_value(), "beta resurfaced after compaction");
        }

        std::filesystem::remove_all(dir);
    }

    {
        const auto dir = temp_path("mini_kv_storage_engine_test_partial_wal");
        kv::storage::StorageOptions options;
        options.data_dir = dir;
        options.memtable_flush_threshold = 1000;
        options.background_compaction = false;
        {
            kv::storage::StorageEngine engine(options);
            engine.open();
            engine.put("safe", "record");
            engine.put("partial", "should-not-recover");
        }

        auto wal = dir / "wal.log";
        auto size = std::filesystem::file_size(wal);
        std::filesystem::resize_file(wal, size - 7);

        {
            kv::storage::StorageEngine recovered(options);
            recovered.open();
            require(recovered.get("safe").value() == "record", "safe record missing after partial WAL");
            require(!recovered.get("partial").has_value(), "partial WAL record was recovered");
        }
        std::filesystem::remove_all(dir);
    }

    {
        const auto dir = temp_path("mini_kv_storage_engine_test_tombstone");
        kv::storage::StorageOptions options;
        options.data_dir = dir;
        options.memtable_flush_threshold = 1;
        options.background_compaction = false;

        {
            kv::storage::StorageEngine engine(options);
            engine.open();
            engine.put("doomed", "old");
            engine.erase("doomed");
            require(!engine.get("doomed").has_value(), "doomed key visible before compaction");
            require(engine.sstable_count() >= 2, "expected multiple SSTables before compaction");
            engine.compact();
            require(!engine.get("doomed").has_value(), "doomed key resurfaced after compaction");
            require(engine.sstable_count() == 1, "expected one SSTable after compaction");
        }
        std::filesystem::remove_all(dir);
    }

    std::cout << "storage_engine_test passed\n";
    return 0;
}
