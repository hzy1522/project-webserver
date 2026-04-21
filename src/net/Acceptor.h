#pragma once                         // 头文件卫士
#include "Socket.h"                 // Socket 类
#include "Channel.h"                // Channel 类
#include <functional>               // std::function 回调
#include <netinet/in.h>             // sockaddr_in 地址结构

class EventLoop;  // 前向声明，只用到指针

// Acceptor：运行在主 Reactor（主线程），专门负责 accept 新连接
// 主从 Reactor 架构中，主 Reactor 只做一件事：accept 新连接，然后扔给子 Reactor
class Acceptor {
public:
    // 新连接到来时的回调函数类型
    // 参数：新连接的 sockfd，对端地址
    using NewConnectionCallback = std::function<void(int sockfd, const sockaddr_in&)>;

    // 构造函数：在给定 EventLoop（主 loop）上，绑定 ip:port 准备接受连接
    Acceptor(EventLoop* loop, const std::string& ip, uint16_t port);
    ~Acceptor();

    // 设置新连接回调，由 TcpServer 设置，accept 后调用这个回调把新连接扔出去
    void setNewConnectionCallback(NewConnectionCallback cb) {
        newConnectionCallback_ = std::move(cb);  // 移动语义避免拷贝
    }

    // 开始监听
    void listen();
    // 是否正在监听
    bool isListening() const { return listening_; }

private:
    // 监听 socket 可读事件回调 —— 有新连接到来了，accept 它
    void handleRead();

    EventLoop*             loop_;             // 所属的 EventLoop（主 Reactor）
    Socket                 acceptSocket_;    // 监听 socket
    Channel                acceptChannel_;   // 监听 socket 对应的 Channel，注册到 epoll
    NewConnectionCallback  newConnectionCallback_; // 新连接到来时的回调
    bool                   listening_;        // 是否正在监听
};
