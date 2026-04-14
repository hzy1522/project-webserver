#include "Acceptor.h"
#include "EventLoop.h"

Acceptor::Acceptor(EventLoop* loop, const std::string& ip, uint16_t port)
    : loop_(loop),
      acceptSocket_(Socket::createNonblockingSocket()),
      acceptChannel_(loop, acceptSocket_.fd()),
      listening_(false)
{
    acceptSocket_.setReuseAddr(true);
    acceptSocket_.setReusePort(true);
    sockaddr_in addr = Socket::makeAddress(ip, port);
    acceptSocket_.bindAddress(addr);
    acceptChannel_.setReadCallback([this] { handleRead(); });
}

Acceptor::~Acceptor() {
    acceptChannel_.disableAll();
    acceptChannel_.remove();
}

void Acceptor::listen() {
    listening_ = true;
    acceptSocket_.listen();
    acceptChannel_.enableReading();
}

void Acceptor::handleRead() {
    sockaddr_in peerAddr{};
    // ET 模式下循环 accept 直到 EAGAIN
    while (true) {
        int connfd = acceptSocket_.accept(&peerAddr);
        if (connfd >= 0) {
            if (newConnectionCallback_)
                newConnectionCallback_(connfd, peerAddr);
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
        }
    }
}
