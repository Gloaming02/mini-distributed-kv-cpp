#include "net/protocol.h"
#include "net/socket.h"
#include "server/kv_server.h"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

using namespace std::chrono_literals;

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

struct RunningServer {
    std::unique_ptr<kv::server::KvServer> server;
    std::thread thread;

    explicit RunningServer(kv::server::ServerConfig config) {
        server = std::make_unique<kv::server::KvServer>(std::move(config));
        auto* ptr = server.get();
        thread = std::thread([ptr] { ptr->run(); });
    }

    ~RunningServer() {
        stop();
    }

    void stop() {
        if (server) {
            server->stop();
        }
        if (thread.joinable()) {
            thread.join();
        }
        server.reset();
    }
};

kv::net::Message request(std::uint16_t port, const kv::net::Message& message) {
    auto connection = kv::net::connect_to("127.0.0.1", port);
    if (!connection.valid()) {
        return kv::net::error("connect failed");
    }
    connection.send_frame(kv::net::encode_message(message));
    auto payload = connection.read_frame();
    if (!payload) {
        return kv::net::error("no response");
    }
    return kv::net::decode_message(*payload);
}

void wait_for_port(std::uint16_t port) {
    kv::net::Message ping;
    ping.type = kv::net::MessageType::Ping;
    for (int i = 0; i < 100; ++i) {
        auto response = request(port, ping);
        if (response.type == kv::net::MessageType::Ok) {
            return;
        }
        std::this_thread::sleep_for(50ms);
    }
    require(false, "server did not become ready");
}

void wait_for_value(std::uint16_t port, const std::string& key, const std::string& expected) {
    kv::net::Message get;
    get.type = kv::net::MessageType::Get;
    get.key = key;
    for (int i = 0; i < 100; ++i) {
        auto response = request(port, get);
        if (response.type == kv::net::MessageType::Value && response.value == expected) {
            return;
        }
        std::this_thread::sleep_for(50ms);
    }
    require(false, "value did not converge");
}

void wait_for_not_found(std::uint16_t port, const std::string& key) {
    kv::net::Message get;
    get.type = kv::net::MessageType::Get;
    get.key = key;
    for (int i = 0; i < 100; ++i) {
        auto response = request(port, get);
        if (response.type == kv::net::MessageType::NotFound) {
            return;
        }
        std::this_thread::sleep_for(50ms);
    }
    require(false, "delete did not converge");
}

void send_dribbled_ping(std::uint16_t port) {
    kv::net::Message ping;
    ping.type = kv::net::MessageType::Ping;
    auto payload = kv::net::encode_message(ping);
    const auto size = static_cast<std::uint32_t>(payload.size());
    std::string frame;
    frame.push_back(static_cast<char>((size >> 24u) & 0xffu));
    frame.push_back(static_cast<char>((size >> 16u) & 0xffu));
    frame.push_back(static_cast<char>((size >> 8u) & 0xffu));
    frame.push_back(static_cast<char>(size & 0xffu));
    frame += payload;

    auto connection = kv::net::connect_to("127.0.0.1", port);
    require(connection.valid(), "dribble connection failed");
    for (char byte : frame) {
        std::string chunk;
        chunk.push_back(byte);
        const auto sent = connection.send_bytes(chunk);
        require(sent, "dribble send failed");
        std::this_thread::sleep_for(1ms);
    }
    auto response_payload = connection.read_frame();
    require(response_payload.has_value(), "dribble response missing");
    auto response = kv::net::decode_message(*response_payload);
    require(response.type == kv::net::MessageType::Ok, "dribble ping failed");
}

}  // namespace

int main() {
    constexpr std::uint16_t leader_port = 18101;
    constexpr std::uint16_t follower_port = 18102;
    const auto root = temp_path("mini_kv_replication_test");

    kv::server::ServerConfig leader_config;
    leader_config.node_id = "leader";
    leader_config.port = leader_port;
    leader_config.leader = true;
    leader_config.storage.data_dir = root / "leader";
    leader_config.storage.background_compaction = false;
    leader_config.peers.push_back({"127.0.0.1", follower_port});

    kv::server::ServerConfig follower_config;
    follower_config.node_id = "follower";
    follower_config.port = follower_port;
    follower_config.storage.data_dir = root / "follower";
    follower_config.storage.background_compaction = false;
    follower_config.leader_address = kv::server::Peer{"127.0.0.1", leader_port};

    RunningServer leader(leader_config);
    wait_for_port(leader_port);
    RunningServer follower(follower_config);
    wait_for_port(follower_port);

    kv::net::Message put;
    put.type = kv::net::MessageType::Put;
    put.key = "binary";
    put.value = std::string("line1\nline2\0tail", 16);
    require(request(leader_port, put).type == kv::net::MessageType::Ok, "leader PUT failed");
    wait_for_value(follower_port, "binary", put.value);

    kv::net::Message follower_write;
    follower_write.type = kv::net::MessageType::Put;
    follower_write.key = "bad";
    follower_write.value = "write";
    auto rejected = request(follower_port, follower_write);
    require(rejected.type == kv::net::MessageType::Error, "follower write was not rejected");
    require(rejected.value.find("not leader") != std::string::npos, "follower rejection missed leader error");

    kv::net::Message del;
    del.type = kv::net::MessageType::Delete;
    del.key = "binary";
    require(request(leader_port, del).type == kv::net::MessageType::Ok, "leader DELETE failed");
    wait_for_not_found(follower_port, "binary");

    send_dribbled_ping(leader_port);

    follower.stop();

    kv::net::Message missed;
    missed.type = kv::net::MessageType::Put;
    missed.key = "missed";
    missed.value = "while follower down";
    require(request(leader_port, missed).type == kv::net::MessageType::Ok, "leader PUT while follower down failed");

    RunningServer restarted_follower(follower_config);
    wait_for_port(follower_port);
    wait_for_value(follower_port, "missed", missed.value);

    restarted_follower.stop();
    leader.stop();
    std::filesystem::remove_all(root);
    std::cout << "replication_test passed\n";
    return 0;
}
