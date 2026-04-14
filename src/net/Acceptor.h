#pragma once
#include "Socket.h"
#include "Channel.h"
#include <functional>
#include <netinet/in.h>

class EventLoop;

// Acceptor 运行在主 loop（main Reactor），负责 accept 新连接
class Acceptor {
public:
    using NewConnectionCallback = std::function<void(int sockfd, const sockaddr_in&)>;

    Acceptor(EventLoop* loop, const std::string& ip, uint16_t port);
    ~Acceptor();

    void setNewConnectionCallback(NewConnectionCallback cb) {
        newConnectionCallback_ = std::move(cb);
    }

    void listen();
    bool isListening() const { return listening_; }

private:
    void handleRead();

    EventLoop*             loop_;
    Socket                 acceptSocket_;
    Channel                acceptChannel_;
    NewConnectionCallback  newConnectionCallback_;
    bool                   listening_;
};
