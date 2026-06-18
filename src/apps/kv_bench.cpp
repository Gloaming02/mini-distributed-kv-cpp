#include "storage/storage_engine.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

template <typename Fn>
double ops_per_second(std::size_t ops, Fn&& fn) {
    const auto start = std::chrono::steady_clock::now();
    fn();
    const auto end = std::chrono::steady_clock::now();
    const auto seconds = std::chrono::duration<double>(end - start).count();
    return static_cast<double>(ops) / seconds;
}

}  // namespace

int main(int argc, char** argv) {
    std::size_t ops = 50000;
    if (argc == 2) {
        ops = static_cast<std::size_t>(std::stoull(argv[1]));
    }

    const auto dir = std::filesystem::temp_directory_path() / "mini_kv_bench";
    std::filesystem::remove_all(dir);

    kv::storage::StorageOptions options;
    options.data_dir = dir;
    options.memtable_flush_threshold = 4096;

    {
        kv::storage::StorageEngine engine(options);
        engine.open();

        const auto put_rate = ops_per_second(ops, [&] {
            for (std::size_t i = 0; i < ops; ++i) {
                engine.put("key-" + std::to_string(i), "value-" + std::to_string(i));
            }
        });

        std::mt19937_64 rng(42);
        std::uniform_int_distribution<std::size_t> dist(0, ops - 1);
        const auto get_rate = ops_per_second(ops, [&] {
            for (std::size_t i = 0; i < ops; ++i) {
                auto value = engine.get("key-" + std::to_string(dist(rng)));
                if (!value) {
                    throw std::runtime_error("missing benchmark key");
                }
            }
        });

        std::cout << "sequential_put_ops_per_sec=" << static_cast<std::uint64_t>(put_rate) << '\n';
        std::cout << "random_get_ops_per_sec=" << static_cast<std::uint64_t>(get_rate) << '\n';
    }
    std::filesystem::remove_all(dir);
    return 0;
}
