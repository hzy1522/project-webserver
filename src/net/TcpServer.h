#pragma once
#include "Acceptor.h"
#include "TcpConnection.h"
#include "../base/ThreadPool.h"
#include <unordered_map>
#include <atomic>
#include <string>

class EventLoop;

// TcpServer：主 Reactor（main loop）+ 线程池（sub Reactors）
class TcpServer {
public:
    TcpServer(EventLoop* mainLoop,
              const std::string& ip,
              uint16_t port,
              int threadNum = 0);
    ~TcpServer();

    void start();

    void setConnectionCallback   (TcpConnection::ConnectionCallback cb)    { connectionCallback_    = std::move(cb); }
    void setMessageCallback      (TcpConnection::MessageCallback cb)       { messageCallback_       = std::move(cb); }
    void setWriteCompleteCallback(TcpConnection::WriteCompleteCallback cb) { writeCompleteCallback_ = std::move(cb); }

private:
    void newConnection(int sockfd, const sockaddr_in& peerAddr);
    void removeConnection(const TcpConnectionPtr& conn);

    using ConnectionMap = std::unordered_map<int, TcpConnectionPtr>;

    EventLoop*    mainLoop_;
    Acceptor      acceptor_;
    ThreadPool    threadPool_;

    std::vector<std::unique_ptr<EventLoop>> subLoops_;
    std::atomic<int>                        nextLoopIdx_;

    ConnectionMap connections_;

    TcpConnection::ConnectionCallback    connectionCallback_;
    TcpConnection::MessageCallback       messageCallback_;
    TcpConnection::WriteCompleteCallback writeCompleteCallback_;

    std::atomic<bool> started_;
};
