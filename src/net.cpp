#include "ospfd/net.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#endif

#include <cstring>

namespace ospfd {

Socket::Socket() : fd_(INVALID_SOCKET_FD) {}

Socket::~Socket() {
    if (fd_ != INVALID_SOCKET_FD) {
#ifdef _WIN32
        ::closesocket(fd_);
#else
        ::close(fd_);
#endif
    }
}

Socket::Socket(Socket&& other) noexcept : fd_(other.fd_) {
    other.fd_ = INVALID_SOCKET_FD;
}

Socket& Socket::operator=(Socket&& other) noexcept {
    if (this != &other) {
        if (fd_ != INVALID_SOCKET_FD) {
#ifdef _WIN32
            ::closesocket(fd_);
#else
            ::close(fd_);
#endif
        }
        fd_ = other.fd_;
        other.fd_ = INVALID_SOCKET_FD;
    }
    return *this;
}

bool Socket::bind(const std::string& addr, uint16_t port) {
    if (fd_ != INVALID_SOCKET_FD) {
        return false;
    }

#ifdef _WIN32
    fd_ = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#else
    fd_ = ::socket(AF_INET, SOCK_DGRAM, 0);
#endif
    if (fd_ == INVALID_SOCKET_FD) {
        return false;
    }

    sockaddr_in sin{};
    sin.sin_family = AF_INET;
    sin.sin_port = ::htons(port);
    if (::inet_pton(AF_INET, addr.c_str(), &sin.sin_addr) != 1) {
        return false;
    }

    if (::bind(fd_, reinterpret_cast<sockaddr*>(&sin), sizeof(sin)) != 0) {
#ifdef _WIN32
        ::closesocket(fd_);
#else
        ::close(fd_);
#endif
        fd_ = INVALID_SOCKET_FD;
        return false;
    }

    return true;
}

bool Socket::send_to(const std::string& addr, uint16_t port, const std::vector<uint8_t>& data) {
    if (fd_ == INVALID_SOCKET_FD) {
        return false;
    }

    sockaddr_in sin{};
    sin.sin_family = AF_INET;
    sin.sin_port = ::htons(port);
    if (::inet_pton(AF_INET, addr.c_str(), &sin.sin_addr) != 1) {
        return false;
    }

    auto rv = ::sendto(fd_, reinterpret_cast<const char*>(data.data()),
                       static_cast<int>(data.size()), 0,
                       reinterpret_cast<sockaddr*>(&sin), sizeof(sin));
    return rv >= 0;
}

std::ptrdiff_t Socket::recv_from(std::vector<uint8_t>& buffer, std::string& from_addr, uint16_t& from_port) {
    if (fd_ == INVALID_SOCKET_FD) {
        return -1;
    }

    sockaddr_in sin{};
#ifdef _WIN32
    int addr_len = sizeof(sin);
#else
    socklen_t addr_len = sizeof(sin);
#endif

    auto rv = ::recvfrom(fd_, reinterpret_cast<char*>(buffer.data()),
                         static_cast<int>(buffer.size()), 0,
                         reinterpret_cast<sockaddr*>(&sin), &addr_len);
    if (rv < 0) {
        return -1;
    }

    char addr_buf[INET_ADDRSTRLEN];
    if (::inet_ntop(AF_INET, &sin.sin_addr, addr_buf, sizeof(addr_buf))) {
        from_addr = addr_buf;
    }
    from_port = ::ntohs(sin.sin_port);

    return rv;
}

socket_fd_t Socket::fd() const {
    return fd_;
}

} // namespace ospfd
