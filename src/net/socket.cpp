#include "net/socket.h"

#include <array>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using socket_len_t = int;
namespace {
constexpr std::intptr_t invalid_socket_value = static_cast<std::intptr_t>(INVALID_SOCKET);
void ensure_network_ready() {
    static bool initialized = [] {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
            throw std::runtime_error("WSAStartup failed");
        }
        return true;
    }();
    (void)initialized;
}
void close_socket(std::intptr_t fd) {
    closesocket(static_cast<SOCKET>(fd));
}
}
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>
#include <unistd.h>
using socket_len_t = socklen_t;
namespace {
constexpr std::intptr_t invalid_socket_value = -1;
void ensure_network_ready() {}
void close_socket(std::intptr_t fd) {
    ::close(static_cast<int>(fd));
}
}
#endif

namespace kv::net {

TcpConnection::TcpConnection() : fd_(invalid_socket_value) {}

TcpConnection::TcpConnection(std::intptr_t fd) : fd_(fd) {}

TcpConnection::TcpConnection(TcpConnection&& other) noexcept : fd_(std::exchange(other.fd_, invalid_socket_value)) {}

TcpConnection& TcpConnection::operator=(TcpConnection&& other) noexcept {
    if (this != &other) {
        close();
        fd_ = std::exchange(other.fd_, invalid_socket_value);
    }
    return *this;
}

TcpConnection::~TcpConnection() {
    close();
}

bool TcpConnection::valid() const {
    return fd_ != invalid_socket_value;
}

void TcpConnection::close() {
    if (valid()) {
        close_socket(fd_);
        fd_ = invalid_socket_value;
    }
}

bool TcpConnection::send_line(const std::string& line) {
    std::string payload = line;
    if (payload.empty() || payload.back() != '\n') {
        payload.push_back('\n');
    }

    return send_all(payload.data(), payload.size());
}

std::optional<std::string> TcpConnection::read_line() {
    std::string line;
    char c = '\0';
    while (true) {
#ifdef _WIN32
        int received = ::recv(static_cast<SOCKET>(fd_), &c, 1, 0);
#else
        ssize_t received = ::recv(static_cast<int>(fd_), &c, 1, 0);
#endif
        if (received <= 0) {
            return std::nullopt;
        }
        if (c == '\n') {
            break;
        }
        if (c != '\r') {
            line.push_back(c);
        }
    }
    return line;
}

bool TcpConnection::send_bytes(const std::string& bytes) {
    return send_all(bytes.data(), bytes.size());
}

bool TcpConnection::send_frame(const std::string& payload) {
    if (payload.size() > 64u * 1024u * 1024u) {
        return false;
    }
    const auto size = static_cast<std::uint32_t>(payload.size());
    std::array<char, 4> header{
        static_cast<char>((size >> 24u) & 0xffu),
        static_cast<char>((size >> 16u) & 0xffu),
        static_cast<char>((size >> 8u) & 0xffu),
        static_cast<char>(size & 0xffu),
    };
    return send_all(header.data(), header.size()) && send_all(payload.data(), payload.size());
}

std::optional<std::string> TcpConnection::read_frame() {
    std::array<char, 4> header{};
    if (!recv_all(header.data(), header.size())) {
        return std::nullopt;
    }
    std::uint32_t size = 0;
    for (char byte : header) {
        size = (size << 8u) | static_cast<unsigned char>(byte);
    }
    if (size > 64u * 1024u * 1024u) {
        return std::nullopt;
    }
    std::string payload(size, '\0');
    if (!payload.empty() && !recv_all(payload.data(), payload.size())) {
        return std::nullopt;
    }
    return payload;
}

bool TcpConnection::send_all(const char* data, std::size_t size) {
    std::size_t remaining = size;
    while (remaining > 0) {
#ifdef _WIN32
        int sent = ::send(static_cast<SOCKET>(fd_), data, static_cast<int>(remaining), 0);
#else
        ssize_t sent = ::send(static_cast<int>(fd_), data, remaining, 0);
#endif
        if (sent <= 0) {
            return false;
        }
        data += sent;
        remaining -= static_cast<std::size_t>(sent);
    }
    return true;
}

bool TcpConnection::recv_all(char* data, std::size_t size) {
    std::size_t remaining = size;
    while (remaining > 0) {
#ifdef _WIN32
        int received = ::recv(static_cast<SOCKET>(fd_), data, static_cast<int>(remaining), 0);
#else
        ssize_t received = ::recv(static_cast<int>(fd_), data, remaining, 0);
#endif
        if (received <= 0) {
            return false;
        }
        data += received;
        remaining -= static_cast<std::size_t>(received);
    }
    return true;
}

TcpListener::TcpListener() : fd_(invalid_socket_value) {}

TcpListener::~TcpListener() {
    close();
}

void TcpListener::bind_and_listen(std::uint16_t port) {
    ensure_network_ready();
    fd_ = static_cast<std::intptr_t>(::socket(AF_INET, SOCK_STREAM, 0));
    if (fd_ == invalid_socket_value) {
        throw std::runtime_error("failed to create listener socket");
    }

    int yes = 1;
    setsockopt(
#ifdef _WIN32
        static_cast<SOCKET>(fd_),
#else
        static_cast<int>(fd_),
#endif
        SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);

    if (::bind(
#ifdef _WIN32
            static_cast<SOCKET>(fd_),
#else
            static_cast<int>(fd_),
#endif
            reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
        throw std::runtime_error("failed to bind listener socket");
    }

    if (::listen(
#ifdef _WIN32
            static_cast<SOCKET>(fd_),
#else
            static_cast<int>(fd_),
#endif
            64) != 0) {
        throw std::runtime_error("failed to listen on socket");
    }
}

TcpConnection TcpListener::accept() {
    sockaddr_in client{};
    socket_len_t len = sizeof(client);
    auto client_fd = ::accept(
#ifdef _WIN32
        static_cast<SOCKET>(fd_),
#else
        static_cast<int>(fd_),
#endif
        reinterpret_cast<sockaddr*>(&client), &len);
    return TcpConnection(static_cast<std::intptr_t>(client_fd));
}

void TcpListener::close() {
    if (fd_ != invalid_socket_value) {
        close_socket(fd_);
        fd_ = invalid_socket_value;
    }
}

TcpConnection connect_to(const std::string& host, std::uint16_t port) {
    ensure_network_ready();
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    addrinfo* result = nullptr;
    const auto port_text = std::to_string(port);
    if (getaddrinfo(host.c_str(), port_text.c_str(), &hints, &result) != 0) {
        return {};
    }

    std::intptr_t fd = invalid_socket_value;
    for (auto* rp = result; rp != nullptr; rp = rp->ai_next) {
        fd = static_cast<std::intptr_t>(::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol));
        if (fd == invalid_socket_value) {
            continue;
        }
        if (::connect(
#ifdef _WIN32
                static_cast<SOCKET>(fd),
#else
                static_cast<int>(fd),
#endif
                rp->ai_addr, static_cast<socket_len_t>(rp->ai_addrlen)) == 0) {
            break;
        }
        close_socket(fd);
        fd = invalid_socket_value;
    }

    freeaddrinfo(result);
    return TcpConnection(fd);
}

}  // namespace kv::net
