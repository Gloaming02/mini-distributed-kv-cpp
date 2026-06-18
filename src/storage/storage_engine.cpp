#include "storage/storage_engine.h"

#include "storage/sstable.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace kv::storage {
namespace {

std::uint64_t sstable_id_from_path(const std::filesystem::path& path) {
    const auto stem = path.stem().string();
    const auto pos = stem.find('_');
    if (pos == std::string::npos) {
        return 0;
    }
    return std::stoull(stem.substr(pos + 1));
}

}  // namespace

StorageEngine::StorageEngine(StorageOptions options)
    : options_(std::move(options)),
      wal_(options_.data_dir / "wal.log"),
      history_(options_.data_dir / "history.log") {}

StorageEngine::~StorageEngine() {
    {
        std::lock_guard<std::mutex> guard(mutex_);
        stop_background_ = true;
    }
    if (compaction_thread_.joinable()) {
        compaction_thread_.join();
    }
}

void StorageEngine::open() {
    std::lock_guard<std::mutex> guard(mutex_);
    std::filesystem::create_directories(options_.data_dir);
    std::filesystem::create_directories(sst_dir());
    load_sstable_paths();
    load_sequence_meta();

    for (const auto& record : wal_.replay()) {
        apply_to_memtable(record);
        next_sequence_ = std::max(next_sequence_, record.sequence + 1);
    }
    wal_.open();
    history_.open();
    start_background_compaction();
}

Record StorageEngine::put(const std::string& key, const std::string& value) {
    std::lock_guard<std::mutex> guard(mutex_);
    Record record{RecordType::Put, key, value, next_sequence_++};
    wal_.append(record);
    history_.append(record);
    apply_to_memtable(record);
    persist_sequence_meta();
    if (memtable_.size() >= options_.memtable_flush_threshold) {
        flush_unlocked();
    }
    return record;
}

Record StorageEngine::erase(const std::string& key) {
    std::lock_guard<std::mutex> guard(mutex_);
    Record record{RecordType::Delete, key, "", next_sequence_++};
    wal_.append(record);
    history_.append(record);
    apply_to_memtable(record);
    persist_sequence_meta();
    if (memtable_.size() >= options_.memtable_flush_threshold) {
        flush_unlocked();
    }
    return record;
}

void StorageEngine::apply(const Record& record) {
    std::lock_guard<std::mutex> guard(mutex_);
    if (record.sequence < next_sequence_) {
        return;
    }
    wal_.append(record);
    history_.append(record);
    apply_to_memtable(record);
    next_sequence_ = std::max(next_sequence_, record.sequence + 1);
    persist_sequence_meta();
    if (memtable_.size() >= options_.memtable_flush_threshold) {
        flush_unlocked();
    }
}

std::optional<std::string> StorageEngine::get(const std::string& key) {
    std::lock_guard<std::mutex> guard(mutex_);
    auto mem = memtable_.find(key);
    if (mem != memtable_.end()) {
        if (mem->second.type == RecordType::Delete) {
            return std::nullopt;
        }
        return mem->second.value;
    }

    for (auto it = sstables_.rbegin(); it != sstables_.rend(); ++it) {
        auto record = SSTable::find(*it, key);
        if (!record) {
            continue;
        }
        if (record->type == RecordType::Delete) {
            return std::nullopt;
        }
        return record->value;
    }
    return std::nullopt;
}

std::uint64_t StorageEngine::last_sequence() const {
    std::lock_guard<std::mutex> guard(mutex_);
    return next_sequence_ == 0 ? 0 : next_sequence_ - 1;
}

std::vector<Record> StorageEngine::records_after(std::uint64_t sequence) const {
    std::lock_guard<std::mutex> guard(mutex_);
    std::vector<Record> records;
    for (const auto& record : history_.replay()) {
        if (record.sequence > sequence) {
            records.push_back(record);
        }
    }
    std::sort(records.begin(), records.end(), [](const auto& lhs, const auto& rhs) {
        return lhs.sequence < rhs.sequence;
    });
    return records;
}

void StorageEngine::flush() {
    std::lock_guard<std::mutex> guard(mutex_);
    flush_unlocked();
}

void StorageEngine::flush_unlocked() {
    if (memtable_.empty()) {
        return;
    }

    std::vector<Record> records;
    records.reserve(memtable_.size());
    for (const auto& [_, record] : memtable_) {
        records.push_back(record);
    }

    auto path = next_sstable_path();
    SSTable::write(path, records);
    sstables_.push_back(path);
    memtable_.clear();
    wal_.reset();
}

void StorageEngine::compact() {
    std::lock_guard<std::mutex> guard(mutex_);
    compact_unlocked();
}

void StorageEngine::compact_unlocked() {
    flush_unlocked();
    if (sstables_.size() <= 1) {
        return;
    }

    std::map<std::string, Record> latest;
    for (const auto& table : sstables_) {
        for (const auto& record : SSTable::read_all(table)) {
            auto found = latest.find(record.key);
            if (found == latest.end() || record.sequence > found->second.sequence) {
                latest[record.key] = record;
            }
        }
    }

    std::vector<Record> compacted;
    for (const auto& [_, record] : latest) {
        if (record.type == RecordType::Put) {
            compacted.push_back(record);
        }
    }

    auto compacted_path = next_sstable_path();
    SSTable::write(compacted_path, compacted);

    for (const auto& table : sstables_) {
        std::filesystem::remove(table);
    }
    sstables_.clear();
    sstables_.push_back(compacted_path);
}

std::size_t StorageEngine::sstable_count() const {
    std::lock_guard<std::mutex> guard(mutex_);
    return sstables_.size();
}

void StorageEngine::apply_to_memtable(const Record& record) {
    auto found = memtable_.find(record.key);
    if (found == memtable_.end() || record.sequence >= found->second.sequence) {
        memtable_[record.key] = record;
    }
}

void StorageEngine::start_background_compaction() {
    if (!options_.background_compaction || compaction_thread_.joinable()) {
        return;
    }
    compaction_thread_ = std::thread(&StorageEngine::background_compaction_loop, this);
}

void StorageEngine::background_compaction_loop() {
    while (true) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        std::lock_guard<std::mutex> guard(mutex_);
        if (stop_background_) {
            return;
        }
        if (sstables_.size() >= options_.compaction_sstable_threshold) {
            compact_unlocked();
        }
    }
}

std::filesystem::path StorageEngine::sst_dir() const {
    return options_.data_dir / "sst";
}

std::filesystem::path StorageEngine::sequence_meta_path() const {
    return options_.data_dir / "sequence.meta";
}

std::filesystem::path StorageEngine::next_sstable_path() {
    return sst_dir() / ("sst_" + std::to_string(next_sstable_id_++) + ".db");
}

void StorageEngine::load_sequence_meta() {
    std::ifstream in(sequence_meta_path());
    std::uint64_t sequence = 0;
    if (in >> sequence) {
        next_sequence_ = std::max(next_sequence_, sequence + 1);
    }
}

void StorageEngine::persist_sequence_meta() {
    const auto tmp = sequence_meta_path().string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::trunc);
        if (!out) {
            throw std::runtime_error("failed to write sequence metadata");
        }
        out << (next_sequence_ - 1) << '\n';
    }
    std::error_code ec;
    std::filesystem::rename(tmp, sequence_meta_path(), ec);
    if (ec) {
        std::filesystem::remove(sequence_meta_path());
        std::filesystem::rename(tmp, sequence_meta_path());
    }
}

void StorageEngine::load_sstable_paths() {
    sstables_.clear();
    next_sstable_id_ = 1;

    for (const auto& entry : std::filesystem::directory_iterator(sst_dir())) {
        if (!entry.is_regular_file() || entry.path().extension() != ".db") {
            continue;
        }
        sstables_.push_back(entry.path());
        next_sstable_id_ = std::max(next_sstable_id_, sstable_id_from_path(entry.path()) + 1);
        for (const auto& record : SSTable::read_all(entry.path())) {
            next_sequence_ = std::max(next_sequence_, record.sequence + 1);
        }
    }

    std::sort(sstables_.begin(), sstables_.end(), [](const auto& lhs, const auto& rhs) {
        return sstable_id_from_path(lhs) < sstable_id_from_path(rhs);
    });
}

}  // namespace kv::storage
