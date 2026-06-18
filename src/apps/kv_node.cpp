#include "server/kv_server.h"

#include <iostream>
#include <string>
#include <utility>

namespace {

void usage() {
    std::cerr << "usage: kv_node --id <id> --port <port> --data <dir> [--leader]\n"
              << "               [--peer host:port] [--leader-addr host:port] [--sync-acks n]\n";
}

}  // namespace

int main(int argc, char** argv) {
    kv::server::ServerConfig config;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--id" && i + 1 < argc) {
            config.node_id = argv[++i];
        } else if (arg == "--port" && i + 1 < argc) {
            config.port = static_cast<std::uint16_t>(std::stoi(argv[++i]));
        } else if (arg == "--data" && i + 1 < argc) {
            config.storage.data_dir = argv[++i];
        } else if (arg == "--leader") {
            config.leader = true;
        } else if (arg == "--peer" && i + 1 < argc) {
            config.peers.push_back(kv::server::parse_peer(argv[++i]));
        } else if (arg == "--leader-addr" && i + 1 < argc) {
            config.leader_address = kv::server::parse_peer(argv[++i]);
        } else if (arg == "--sync-acks" && i + 1 < argc) {
            config.required_follower_acks = static_cast<std::size_t>(std::stoull(argv[++i]));
        } else if (arg == "--flush-threshold" && i + 1 < argc) {
            config.storage.memtable_flush_threshold = static_cast<std::size_t>(std::stoull(argv[++i]));
        } else {
            usage();
            return 1;
        }
    }

    try {
        kv::server::KvServer server(std::move(config));
        server.run();
    } catch (const std::exception& ex) {
        std::cerr << "node failed: " << ex.what() << '\n';
        return 1;
    }
    return 0;
}
