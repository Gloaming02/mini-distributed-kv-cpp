#pragma once

#include "storage/record.h"
#include "storage/wal.h"

#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace kv::storage {

struct StorageOptions {
    std::filesystem::path data_dir{"data"};
    std::size_t memtable_flush_threshold{1024};
    std::size_t compaction_sstable_threshold{4};
    bool background_compaction{true};
};

class StorageEngine {
public:
    explicit StorageEngine(StorageOptions options);
    ~StorageEngine();
    StorageEngine(const StorageEngine&) = delete;
    StorageEngine& operator=(const StorageEngine&) = delete;

    void open();
    Record put(const std::string& key, const std::string& value);
    Record erase(const std::string& key);
    void apply(const Record& record);
    std::optional<std::string> get(const std::string& key);
    std::uint64_t last_sequence() const;
    std::vector<Record> records_after(std::uint64_t sequence) const;
    void flush();
    void compact();
    std::size_t sstable_count() const;

private:
    void apply_to_memtable(const Record& record);
    void flush_unlocked();
    void compact_unlocked();
    void start_background_compaction();
    void background_compaction_loop();
    std::filesystem::path sst_dir() const;
    std::filesystem::path sequence_meta_path() const;
    std::filesystem::path next_sstable_path();
    void load_sstable_paths();
    void load_sequence_meta();
    void persist_sequence_meta();

    StorageOptions options_;
    Wal wal_;
    Wal history_;
    mutable std::mutex mutex_;
    std::map<std::string, Record> memtable_;
    std::vector<std::filesystem::path> sstables_;
    std::uint64_t next_sequence_{1};
    std::uint64_t next_sstable_id_{1};
    bool stop_background_{false};
    std::thread compaction_thread_;
};

}  // namespace kv::storage
