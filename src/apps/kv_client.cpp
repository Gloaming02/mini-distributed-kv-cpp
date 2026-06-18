#include "common/codec.h"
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

    std::string request;
    if (command == "GET" && argc == 5) {
        request = "GET " + kv::common::hex_encode(argv[4]);
    } else if (command == "PUT" && argc >= 6) {
        std::ostringstream value;
        for (int i = 5; i < argc; ++i) {
            if (i > 5) value << ' ';
            value << argv[i];
        }
        request = "PUT " + kv::common::hex_encode(argv[4]) + " " + kv::common::hex_encode(value.str());
    } else if (command == "DELETE" && argc == 5) {
        request = "DELETE " + kv::common::hex_encode(argv[4]);
    } else if (command == "COMPACT" && argc == 4) {
        request = "COMPACT";
    } else {
        usage();
        return 1;
    }

    auto connection = kv::net::connect_to(host, port);
    if (!connection.valid()) {
        std::cerr << "failed to connect\n";
        return 2;
    }

    connection.send_line(request);
    auto response = connection.read_line();
    if (!response) {
        std::cerr << "no response\n";
        return 3;
    }

    if (response->rfind("OK ", 0) == 0) {
        std::cout << kv::common::hex_decode(response->substr(3)) << '\n';
    } else {
        std::cout << *response << '\n';
    }
    return response->rfind("ERR", 0) == 0 ? 4 : 0;
}
