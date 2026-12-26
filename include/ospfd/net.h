#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

namespace ospfd {

#ifdef _WIN32
using socket_fd_t = SOCKET;
constexpr socket_fd_t INVALID_SOCKET_FD = INVALID_SOCKET;
#else
using socket_fd_t = int;
constexpr socket_fd_t INVALID_SOCKET_FD = -1;
#endif

// RAII wrapper around a UDP socket. Works with POSIX sockets on Linux/macOS
// and with Winsock2 on Windows so the daemon can be built and run natively on
// Windows without WSL or Docker.
class Socket {
public:
    Socket();
    ~Socket();

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

    Socket(Socket&& other) noexcept;
    Socket& operator=(Socket&& other) noexcept;

    bool bind(const std::string& addr, uint16_t port);
    bool send_to(const std::string& addr, uint16_t port, const std::vector<uint8_t>& data);
    std::ptrdiff_t recv_from(std::vector<uint8_t>& buffer, std::string& from_addr, uint16_t& from_port);

    socket_fd_t fd() const;

private:
    socket_fd_t fd_;
};

} // namespace ospfd
