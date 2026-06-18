#pragma once

#include "net/socket.h"
#include "storage/storage_engine.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace kv::server {

struct Peer {
    std::string host;
    std::uint16_t port;
};

struct ServerConfig {
    std::string node_id{"node"};
    std::uint16_t port{7001};
    bool leader{false};
    storage::StorageOptions storage;
    std::vector<Peer> peers;
};

class KvServer {
public:
    explicit KvServer(ServerConfig config);
    void run();
    void stop();

private:
    void handle_connection(net::TcpConnection connection);
    std::string handle_command(const std::string& line);
    void replicate(const std::string& command);

    ServerConfig config_;
    storage::StorageEngine engine_;
    net::TcpListener listener_;
    std::atomic<bool> running_{false};
};

Peer parse_peer(const std::string& text);

}  // namespace kv::server
