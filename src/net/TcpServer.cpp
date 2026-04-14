#include "TcpServer.h"
#include "EventLoop.h"
#include <cassert>
#include <thread>
#include <sys/syscall.h>

TcpServer::TcpServer(EventLoop* mainLoop,
                     const std::string& ip,
                     uint16_t port,
                     int threadNum)
    : mainLoop_(mainLoop),
      acceptor_(mainLoop, ip, port),
      threadPool_(0),    // 不用 ThreadPool 做 IO，用 subLoops
      nextLoopIdx_(0),
      started_(false)
{
    // 创建 sub EventLoops，每个运行在独立线程
    int numLoops = (threadNum > 0) ? threadNum
                                   : static_cast<int>(std::thread::hardware_concurrency());
    for (int i = 0; i < numLoops; ++i) {
        subLoops_.push_back(std::make_unique<EventLoop>());
    }

    acceptor_.setNewConnectionCallback(
        [this](int fd, const sockaddr_in& addr) {
            newConnection(fd, addr);
        });
}

TcpServer::~TcpServer() {
    for (auto& loop : subLoops_)
        loop->quit();
}

void TcpServer::start() {
    if (started_.exchange(true)) return;

    // 在各自线程中运行 sub loops
    for (auto& loop : subLoops_) {
        EventLoop* l = loop.get();
        std::thread([l] { l->loop(); }).detach();
    }

    mainLoop_->runInLoop([this] { acceptor_.listen(); });
}

void TcpServer::newConnection(int sockfd, const sockaddr_in& peerAddr) {
    // 轮询选择 sub loop
    int idx = nextLoopIdx_.fetch_add(1) % static_cast<int>(subLoops_.size());
    EventLoop* ioLoop = subLoops_[idx].get();

    sockaddr_in localAddr{};
    auto conn = std::make_shared<TcpConnection>(ioLoop, sockfd, localAddr, peerAddr);
    connections_[sockfd] = conn;

    conn->setConnectionCallback(connectionCallback_);
    conn->setMessageCallback(messageCallback_);
    conn->setWriteCompleteCallback(writeCompleteCallback_);
    conn->setCloseCallback([this](const TcpConnectionPtr& c) {
        removeConnection(c);
    });

    ioLoop->runInLoop([conn] { conn->connectEstablished(); });
}

void TcpServer::removeConnection(const TcpConnectionPtr& conn) {
    mainLoop_->runInLoop([this, conn] {
        connections_.erase(conn->fd());
        conn->getLoop()->runInLoop([conn] { conn->connectDestroyed(); });
    });
}
