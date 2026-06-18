#include "server/kv_server.h"

#include "net/protocol.h"

#include <iostream>
#include <stdexcept>
#include <utility>

namespace kv::server {

KvServer::KvServer(ServerConfig config)
    : config_(std::move(config)), engine_(config_.storage) {}

void KvServer::run() {
    engine_.open();
    if (!config_.leader) {
        catch_up_from_leader();
    }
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
    auto payload = connection.read_frame();
    if (!payload) {
        return;
    }

    net::Message response;
    try {
        response = handle_message(net::decode_message(*payload));
    } catch (const std::exception& ex) {
        response = net::error(ex.what());
    }
    connection.send_frame(net::encode_message(response));
}

net::Message KvServer::handle_message(const net::Message& message) {
    switch (message.type) {
    case net::MessageType::Ping:
        return net::ok(engine_.last_sequence());

    case net::MessageType::Get: {
        auto value = engine_.get(message.key);
        if (!value) {
            return net::not_found();
        }
        return net::value(*value);
    }

    case net::MessageType::Put: {
        if (!config_.leader) {
            return net::error("not leader" + leader_hint());
        }
        std::lock_guard<std::mutex> guard(write_mutex_);
        auto record = engine_.put(message.key, message.value);
        const auto acks = replicate(record);
        if (acks < config_.required_follower_acks) {
            return net::error("replication ack requirement not met");
        }
        return net::ok(record.sequence);
    }

    case net::MessageType::Delete: {
        if (!config_.leader) {
            return net::error("not leader" + leader_hint());
        }
        std::lock_guard<std::mutex> guard(write_mutex_);
        auto record = engine_.erase(message.key);
        const auto acks = replicate(record);
        if (acks < config_.required_follower_acks) {
            return net::error("replication ack requirement not met");
        }
        return net::ok(record.sequence);
    }

    case net::MessageType::Replicate:
        for (const auto& record : message.records) {
            engine_.apply(record);
        }
        return net::ok(engine_.last_sequence());

    case net::MessageType::Catchup: {
        net::Message response;
        response.type = net::MessageType::Records;
        response.sequence = engine_.last_sequence();
        response.records = engine_.records_after(message.sequence);
        return response;
    }

    case net::MessageType::Compact:
        engine_.compact();
        return net::ok(engine_.last_sequence());

    default:
        return net::error("unknown message type");
    }
}

std::size_t KvServer::replicate(const storage::Record& record) {
    std::size_t acks = 0;
    for (const auto& peer : config_.peers) {
        auto connection = net::connect_to(peer.host, peer.port);
        if (!connection.valid()) {
            std::cerr << "replication failed: cannot connect to "
                      << peer.host << ":" << peer.port << std::endl;
            continue;
        }
        net::Message request;
        request.type = net::MessageType::Replicate;
        request.sequence = record.sequence;
        request.records.push_back(record);
        connection.send_frame(net::encode_message(request));
        auto response_payload = connection.read_frame();
        if (!response_payload) {
            std::cerr << "replication failed on " << peer.host << ":" << peer.port
                      << " response=<none>" << std::endl;
            continue;
        }
        auto response = net::decode_message(*response_payload);
        if (response.type != net::MessageType::Ok) {
            std::cerr << "replication failed on " << peer.host << ":" << peer.port
                      << " response=" << response.value << std::endl;
            continue;
        }
        ++acks;
    }
    return acks;
}

void KvServer::catch_up_from_leader() {
    if (!config_.leader_address) {
        return;
    }
    auto connection = net::connect_to(config_.leader_address->host, config_.leader_address->port);
    if (!connection.valid()) {
        std::cerr << "catch-up skipped: cannot connect to leader "
                  << config_.leader_address->host << ":" << config_.leader_address->port << std::endl;
        return;
    }

    net::Message request;
    request.type = net::MessageType::Catchup;
    request.sequence = engine_.last_sequence();
    connection.send_frame(net::encode_message(request));
    auto response_payload = connection.read_frame();
    if (!response_payload) {
        std::cerr << "catch-up failed: no leader response" << std::endl;
        return;
    }
    auto response = net::decode_message(*response_payload);
    if (response.type != net::MessageType::Records) {
        std::cerr << "catch-up failed: " << response.value << std::endl;
        return;
    }
    for (const auto& record : response.records) {
        engine_.apply(record);
    }
    if (!response.records.empty()) {
        std::cout << config_.node_id << " caught up " << response.records.size()
                  << " records from leader" << std::endl;
    }
}

std::string KvServer::leader_hint() const {
    if (!config_.leader_address) {
        return "";
    }
    return " leader=" + config_.leader_address->host + ":" + std::to_string(config_.leader_address->port);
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
