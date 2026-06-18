#include "server/kv_server.h"

#include "common/codec.h"

#include <iostream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace kv::server {

KvServer::KvServer(ServerConfig config)
    : config_(std::move(config)), engine_(config_.storage) {}

void KvServer::run() {
    engine_.open();
    listener_.bind_and_listen(config_.port);
    running_ = true;

    std::cout << config_.node_id << " listening on port " << config_.port
              << (config_.leader ? " as leader" : " as follower") << std::endl;

    while (running_) {
        auto connection = listener_.accept();
        if (!connection.valid()) {
            continue;
        }
        std::thread(&KvServer::handle_connection, this, std::move(connection)).detach();
    }
}

void KvServer::stop() {
    running_ = false;
    listener_.close();
}

void KvServer::handle_connection(net::TcpConnection connection) {
    auto line = connection.read_line();
    if (!line) {
        return;
    }

    std::string response;
    try {
        response = handle_command(*line);
    } catch (const std::exception& ex) {
        response = std::string("ERR ") + ex.what();
    }
    connection.send_line(response);
}

std::string KvServer::handle_command(const std::string& line) {
    auto parts = common::split(line, ' ');
    if (parts.empty()) {
        return "ERR empty command";
    }

    const bool replicated = parts[0] == "REPL";
    const std::size_t offset = replicated ? 1 : 0;
    if (parts.size() <= offset) {
        return "ERR malformed command";
    }

    const auto& command = parts[offset];
    if (command == "PING") {
        return "OK PONG";
    }

    if (!replicated && !config_.leader && (command == "PUT" || command == "DELETE")) {
        return "ERR not leader";
    }

    if (command == "GET") {
        if (parts.size() != offset + 2) {
            return "ERR usage: GET <hex-key>";
        }
        auto key = common::hex_decode(parts[offset + 1]);
        auto value = engine_.get(key);
        if (!value) {
            return "NOT_FOUND";
        }
        return "OK " + common::hex_encode(*value);
    }

    if (command == "PUT") {
        if (parts.size() != offset + 3) {
            return "ERR usage: PUT <hex-key> <hex-value>";
        }
        auto key = common::hex_decode(parts[offset + 1]);
        auto value = common::hex_decode(parts[offset + 2]);
        engine_.put(key, value);
        if (!replicated) {
            replicate("REPL PUT " + parts[offset + 1] + " " + parts[offset + 2]);
        }
        return "OK";
    }

    if (command == "DELETE") {
        if (parts.size() != offset + 2) {
            return "ERR usage: DELETE <hex-key>";
        }
        auto key = common::hex_decode(parts[offset + 1]);
        engine_.erase(key);
        if (!replicated) {
            replicate("REPL DELETE " + parts[offset + 1]);
        }
        return "OK";
    }

    if (command == "COMPACT") {
        engine_.compact();
        return "OK";
    }

    return "ERR unknown command";
}

void KvServer::replicate(const std::string& command) {
    for (const auto& peer : config_.peers) {
        auto connection = net::connect_to(peer.host, peer.port);
        if (!connection.valid()) {
            std::cerr << "replication failed: cannot connect to "
                      << peer.host << ":" << peer.port << std::endl;
            continue;
        }
        connection.send_line(command);
        auto response = connection.read_line();
        if (!response || response->rfind("OK", 0) != 0) {
            std::cerr << "replication failed on " << peer.host << ":" << peer.port
                      << " response=" << (response ? *response : "<none>") << std::endl;
        }
    }
}

Peer parse_peer(const std::string& text) {
    auto pos = text.rfind(':');
    if (pos == std::string::npos) {
        throw std::invalid_argument("peer must be host:port");
    }
    Peer peer;
    peer.host = text.substr(0, pos);
    peer.port = static_cast<std::uint16_t>(std::stoi(text.substr(pos + 1)));
    return peer;
}

}  // namespace kv::server
