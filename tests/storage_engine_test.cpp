#include "storage/storage_engine.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace {

std::filesystem::path temp_path(const std::string& name) {
    auto path = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove_all(path);
    return path;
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
            assert(engine.get("alpha").value() == "1");
            assert(engine.get("beta").value() == "two words");

            engine.put("alpha", "2");
            engine.erase("beta");
            assert(engine.get("alpha").value() == "2");
            assert(!engine.get("beta").has_value());
            assert(engine.sstable_count() >= 1);

            engine.put("gamma", "wal-only");
        }

        {
            kv::storage::StorageEngine recovered(options);
            recovered.open();
            assert(recovered.get("alpha").value() == "2");
            assert(!recovered.get("beta").has_value());
            assert(recovered.get("gamma").value() == "wal-only");

            recovered.compact();
            assert(recovered.sstable_count() == 1);
            assert(recovered.get("alpha").value() == "2");
            assert(!recovered.get("beta").has_value());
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
            assert(recovered.get("safe").value() == "record");
            assert(!recovered.get("partial").has_value());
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
            assert(!engine.get("doomed").has_value());
            assert(engine.sstable_count() >= 2);
            engine.compact();
            assert(!engine.get("doomed").has_value());
            assert(engine.sstable_count() == 1);
        }
        std::filesystem::remove_all(dir);
    }

    std::cout << "storage_engine_test passed\n";
    return 0;
}
