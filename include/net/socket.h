#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace kv::net {

class TcpConnection {
public:
    TcpConnection();
    explicit TcpConnection(std::intptr_t fd);
    TcpConnection(const TcpConnection&) = delete;
    TcpConnection& operator=(const TcpConnection&) = delete;
    TcpConnection(TcpConnection&& other) noexcept;
    TcpConnection& operator=(TcpConnection&& other) noexcept;
    ~TcpConnection();

    bool valid() const;
    void close();
    bool send_line(const std::string& line);
    std::optional<std::string> read_line();
    bool send_bytes(const std::string& bytes);
    bool send_frame(const std::string& payload);
    std::optional<std::string> read_frame();

private:
    bool send_all(const char* data, std::size_t size);
    bool recv_all(char* data, std::size_t size);
    std::intptr_t fd_;
};

class TcpListener {
public:
    TcpListener();
    TcpListener(const TcpListener&) = delete;
    TcpListener& operator=(const TcpListener&) = delete;
    ~TcpListener();

    void bind_and_listen(std::uint16_t port);
    TcpConnection accept();
    void close();

private:
    std::intptr_t fd_;
};

TcpConnection connect_to(const std::string& host, std::uint16_t port);

}  // namespace kv::net
