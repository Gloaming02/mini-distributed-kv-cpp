#include "net/protocol.h"
#include "net/socket.h"

#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>

namespace {

void usage() {
    std::cerr << "usage: kv_client <host> <port> GET <key>\n"
              << "       kv_client <host> <port> PUT <key> <value>\n"
              << "       kv_client <host> <port> DELETE <key>\n"
              << "       kv_client <host> <port> COMPACT\n";
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        usage();
        return 1;
    }

    const std::string host = argv[1];
    const auto port = static_cast<std::uint16_t>(std::stoi(argv[2]));
    const std::string command = argv[3];

    kv::net::Message request;
    if (command == "GET" && argc == 5) {
        request.type = kv::net::MessageType::Get;
        request.key = argv[4];
    } else if (command == "PUT" && argc >= 6) {
        std::ostringstream value;
        for (int i = 5; i < argc; ++i) {
            if (i > 5) value << ' ';
            value << argv[i];
        }
        request.type = kv::net::MessageType::Put;
        request.key = argv[4];
        request.value = value.str();
    } else if (command == "DELETE" && argc == 5) {
        request.type = kv::net::MessageType::Delete;
        request.key = argv[4];
    } else if (command == "COMPACT" && argc == 4) {
        request.type = kv::net::MessageType::Compact;
    } else {
        usage();
        return 1;
    }

    auto connection = kv::net::connect_to(host, port);
    if (!connection.valid()) {
        std::cerr << "failed to connect\n";
        return 2;
    }

    connection.send_frame(kv::net::encode_message(request));
    auto response_payload = connection.read_frame();
    if (!response_payload) {
        std::cerr << "no response\n";
        return 3;
    }

    auto response = kv::net::decode_message(*response_payload);
    switch (response.type) {
    case kv::net::MessageType::Ok:
        std::cout << "OK";
        if (response.sequence > 0) {
            std::cout << " seq=" << response.sequence;
        }
        std::cout << '\n';
        return 0;
    case kv::net::MessageType::Value:
        std::cout << response.value << '\n';
        return 0;
    case kv::net::MessageType::NotFound:
        std::cout << "NOT_FOUND\n";
        return 0;
    case kv::net::MessageType::Error:
        std::cout << "ERR " << response.value << '\n';
        return 4;
    default:
        std::cout << "ERR unexpected response\n";
        return 4;
    }
}
