#include "Socket.h"
#include <unistd.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <cstring>
#include <stdexcept>
#include <cerrno>

Socket::~Socket() {
    ::close(sockfd_);
}

void Socket::bindAddress(const sockaddr_in& addr) {
    if (::bind(sockfd_, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) < 0)
        throw std::runtime_error("bind failed");
}

void Socket::listen() {
    if (::listen(sockfd_, SOMAXCONN) < 0)
        throw std::runtime_error("listen failed");
}

int Socket::accept(sockaddr_in* peerAddr) {
    socklen_t len = sizeof(*peerAddr);
    int connfd = ::accept4(sockfd_,
                           reinterpret_cast<sockaddr*>(peerAddr), &len,
                           SOCK_NONBLOCK | SOCK_CLOEXEC);
    return connfd;
}

void Socket::setReuseAddr(bool on) {
    int opt = on ? 1 : 0;
    ::setsockopt(sockfd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
}

void Socket::setReusePort(bool on) {
    int opt = on ? 1 : 0;
    ::setsockopt(sockfd_, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));
}

void Socket::setTcpNoDelay(bool on) {
    int opt = on ? 1 : 0;
    ::setsockopt(sockfd_, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));
}

void Socket::setKeepAlive(bool on) {
    int opt = on ? 1 : 0;
    ::setsockopt(sockfd_, SOL_SOCKET, SO_KEEPALIVE, &opt, sizeof(opt));
}

void Socket::setNonBlocking() {
    int flags = ::fcntl(sockfd_, F_GETFL, 0);
    ::fcntl(sockfd_, F_SETFL, flags | O_NONBLOCK | O_CLOEXEC);
}

int Socket::createNonblockingSocket() {
    int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, IPPROTO_TCP);
    if (fd < 0) throw std::runtime_error("socket create failed");
    return fd;
}

sockaddr_in Socket::makeAddress(const std::string& ip, uint16_t port) {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(port);
    if (ip.empty())
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
    else
        ::inet_pton(AF_INET, ip.c_str(), &addr.sin_addr);
    return addr;
}
