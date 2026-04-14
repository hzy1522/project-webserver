#pragma once
#include <netinet/in.h>
#include <string>

// RAII Socket 封装
class Socket {
public:
    explicit Socket(int sockfd) : sockfd_(sockfd) {}
    ~Socket();

    int  fd() const { return sockfd_; }

    void bindAddress(const sockaddr_in& addr);
    void listen();
    int  accept(sockaddr_in* peerAddr);

    void setReuseAddr(bool on);
    void setReusePort(bool on);
    void setTcpNoDelay(bool on);
    void setKeepAlive(bool on);
    void setNonBlocking();

    static int createNonblockingSocket();
    static sockaddr_in makeAddress(const std::string& ip, uint16_t port);

private:
    int sockfd_;
};
