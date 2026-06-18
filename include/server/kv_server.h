#pragma once

#include "net/socket.h"
#include "net/protocol.h"
#include "storage/storage_engine.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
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
    std::optional<Peer> leader_address;
    std::size_t required_follower_acks{0};
};

class KvServer {
public:
    explicit KvServer(ServerConfig config);
    void run();
    void stop();

private:
    void handle_connection(net::TcpConnection connection);
    net::Message handle_message(const net::Message& message);
    std::size_t replicate(const storage::Record& record);
    void catch_up_from_leader();
    std::string leader_hint() const;

    ServerConfig config_;
    storage::StorageEngine engine_;
    net::TcpListener listener_;
    std::atomic<bool> running_{false};
    std::mutex write_mutex_;
};

Peer parse_peer(const std::string& text);

}  // namespace kv::server
