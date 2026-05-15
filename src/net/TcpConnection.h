#pragma once                         // 头文件卫士
#include "Buffer.h"                  // 读写缓冲区
#include "Socket.h"                 // Socket 封装
#include "Channel.h"                // Channel 封装
#include <functional>               // std::function 回调类型
#include <memory>                   // std::shared_ptr 智能指针
#include <string>                   // std::string
#include <netinet/in.h>             // sockaddr_in 地址结构

class EventLoop;       // 前向声明
class TcpConnection;   // 前向声明

// 给 TcpConnection 起别名，用 shared_ptr 管理生命周期
// 因为可能在处理事件时对象被销毁，所以需要 shared_ptr + weak_ptr tie
using TcpConnectionPtr = std::shared_ptr<TcpConnection>;

// TcpConnection：代表一条**已建立**的 TCP 连接，运行在子 Reactor（IO 线程）
// 封装了一个 TCP 连接的所有状态：读写缓冲区、Channel、连接状态
// 继承 enable_shared_from_this，允许获取自身的 shared_ptr
class TcpConnection : public std::enable_shared_from_this<TcpConnection> {
public:
    // 连接建立/断开时的回调
    using ConnectionCallback    = std::function<void(const TcpConnectionPtr&)>;
    // 收到消息时的回调（有新数据可读），参数：this，输入缓冲区
    using MessageCallback       = std::function<void(const TcpConnectionPtr&, Buffer*)>;
    // 发送完成后的回调
    using WriteCompleteCallback = std::function<void(const TcpConnectionPtr&)>;
    // 连接关闭时的回调
    using CloseCallback         = std::function<void(const TcpConnectionPtr&)>;

    // 构造函数：loop 所属 EventLoop，sockfd 已连接 socket fd
    // localAddr 本端地址，peerAddr 对端地址
    TcpConnection(EventLoop* loop, int sockfd,
                  const sockaddr_in& localAddr,
                  const sockaddr_in& peerAddr);
    ~TcpConnection();

    // 获取所属 EventLoop
    EventLoop* getLoop() const { return loop_; }
    // 获取 socket fd
    int        fd()      const { return socket_.fd(); }
    // 连接是否处于已连接状态
    bool       connected() const { return state_ == kConnected; }

    // 设置各种回调
    void setConnectionCallback   (ConnectionCallback cb)    { connectionCallback_    = std::move(cb); }
    void setMessageCallback      (MessageCallback cb)       { messageCallback_       = std::move(cb); }
    void setWriteCompleteCallback(WriteCompleteCallback cb) { writeCompleteCallback_ = std::move(cb); }
    void setCloseCallback        (CloseCallback cb)         { closeCallback_         = std::move(cb); }

    // 连接建立完成后，注册 Channel 到 epoll，调用 connectionCallback
    void connectEstablished();
    // 连接销毁，清理资源
    void connectDestroyed();

    // 发送数据（对外接口，线程安全，会自动切到 loop 线程执行）
    void send(const std::string& msg);
    void send(const char* data, size_t len);
    // 零拷贝发送静态文件
    void sendFile(const std::string& filePath);
    // 关闭写端（半关闭）
    void shutdown();

    // 获取读写缓冲区指针
    Buffer* inputBuffer()  { return &inputBuffer_; }
    Buffer* outputBuffer() { return &outputBuffer_; }

private:
    // 连接状态枚举
    enum State {
        kDisconnected,    // 已断开
        kConnecting,      // 正在连接（客户端用，服务器这里没用）
        kConnected,       // 已连接，可以读写
        kDisconnecting    // 正在断开
    };

    // Channel 事件回调：可读事件（有数据读）
    void handleRead();
    // Channel 事件回调：可写事件（可以继续写）
    void handleWrite();
    // Channel 事件回调：连接关闭
    void handleClose();
    // Channel 事件回调：发生错误
    void handleError();

    // 在 EventLoop 线程实际发送数据（内部方法）
    void sendInLoop(const char* data, size_t len);
    // 在 EventLoop 线程实际关闭写端
    void shutdownInLoop();

    EventLoop*  loop_;         // 所属的 EventLoop（子 Reactor）
    Socket      socket_;       // 持有的 socket
    Channel     channel_;      // 对应的 Channel，注册到 epoll
    State       state_;        // 当前连接状态

    sockaddr_in localAddr_;    // 本端地址（IP+端口）
    sockaddr_in peerAddr_;     // 对端地址（客户端 IP+端口）

    Buffer      inputBuffer_;  // 输入缓冲区（对端→本端）
    Buffer      outputBuffer_; // 输出缓冲区（本端→对端），应用层写缓存，一次性发不完下次继续发

    ConnectionCallback    connectionCallback_;    // 连接建立回调
    MessageCallback       messageCallback_;       // 收到消息回调
    WriteCompleteCallback writeCompleteCallback_; // 发送完成回调
    CloseCallback         closeCallback_;         // 连接关闭回调
};
