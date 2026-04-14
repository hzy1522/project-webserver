#pragma once
#include "Buffer.h"
#include "Socket.h"
#include "Channel.h"
#include <functional>
#include <memory>
#include <string>
#include <netinet/in.h>

class EventLoop;
class TcpConnection;

using TcpConnectionPtr = std::shared_ptr<TcpConnection>;

// TcpConnection 代表一条已建立的 TCP 连接（sub Reactor 线程持有）
class TcpConnection : public std::enable_shared_from_this<TcpConnection> {
public:
    using ConnectionCallback    = std::function<void(const TcpConnectionPtr&)>;
    using MessageCallback       = std::function<void(const TcpConnectionPtr&, Buffer*)>;
    using WriteCompleteCallback = std::function<void(const TcpConnectionPtr&)>;
    using CloseCallback         = std::function<void(const TcpConnectionPtr&)>;

    TcpConnection(EventLoop* loop, int sockfd,
                  const sockaddr_in& localAddr,
                  const sockaddr_in& peerAddr);
    ~TcpConnection();

    EventLoop* getLoop() const { return loop_; }
    int        fd()      const { return socket_.fd(); }
    bool       connected() const { return state_ == kConnected; }

    void setConnectionCallback   (ConnectionCallback cb)    { connectionCallback_    = std::move(cb); }
    void setMessageCallback      (MessageCallback cb)       { messageCallback_       = std::move(cb); }
    void setWriteCompleteCallback(WriteCompleteCallback cb) { writeCompleteCallback_ = std::move(cb); }
    void setCloseCallback        (CloseCallback cb)         { closeCallback_         = std::move(cb); }

    void connectEstablished();
    void connectDestroyed();

    void send(const std::string& msg);
    void send(const char* data, size_t len);
    void sendFile(const std::string& filePath);
    void shutdown();

    Buffer* inputBuffer()  { return &inputBuffer_; }
    Buffer* outputBuffer() { return &outputBuffer_; }

private:
    enum State { kDisconnected, kConnecting, kConnected, kDisconnecting };

    void handleRead();
    void handleWrite();
    void handleClose();
    void handleError();

    void sendInLoop(const char* data, size_t len);
    void shutdownInLoop();

    EventLoop*  loop_;
    Socket      socket_;
    Channel     channel_;
    State       state_;

    sockaddr_in localAddr_;
    sockaddr_in peerAddr_;

    Buffer      inputBuffer_;
    Buffer      outputBuffer_;

    ConnectionCallback    connectionCallback_;
    MessageCallback       messageCallback_;
    WriteCompleteCallback writeCompleteCallback_;
    CloseCallback         closeCallback_;
};
