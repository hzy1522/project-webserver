#include "Acceptor.h"    // 当前类头文件
#include "EventLoop.h"   // EventLoop 类

// 构造函数：创建监听 socket，绑定地址，注册 Channel
// loop: 所属的 EventLoop（主 Reactor）
// ip/port: 要绑定的地址端口
Acceptor::Acceptor(EventLoop* loop, const std::string& ip, uint16_t port)
    : loop_(loop),                            // 保存 loop 指针
      acceptSocket_(Socket::createNonblockingSocket()),  // 创建非阻塞监听 socket
      acceptChannel_(loop, acceptSocket_.fd()), // 给监听 socket 创建 Channel
      listening_(false)                       // 初始未监听
{
    acceptSocket_.setReuseAddr(true);        // 开启地址复用，解决 TIME_WAIT 问题
    acceptSocket_.setReusePort(true);       // 开启端口复用（可选，这里开了）
    sockaddr_in addr = Socket::makeAddress(ip, port);  // 构造地址结构
    acceptSocket_.bindAddress(addr);        // bind 绑定地址
    acceptChannel_.setReadCallback([this] { handleRead(); }); // 可读事件回调是 handleRead
}

// 析构函数：清理 Channel
Acceptor::~Acceptor() {
    acceptChannel_.disableAll();  // 禁用所有事件监听
    acceptChannel_.remove();      // 从 epoll 中移除 Channel
}

// 开始监听
void Acceptor::listen() {
    listening_ = true;             // 设置监听标志
    acceptSocket_.listen();       // 调用 listen 系统调用
    acceptChannel_.enableReading(); // 注册读事件到 epoll，开始接受连接
}

// 监听 socket 可读事件回调 —— 有新连接到来了
void Acceptor::handleRead() {
    sockaddr_in peerAddr{};        // 对端地址，零初始化
    // ET 模式下必须循环 accept 直到 EAGAIN，因为 ET 只通知一次
    // 同一时间可能多个连接同时到达，必须全部 accept 完
    while (true) {
        int connfd = acceptSocket_.accept(&peerAddr); // accept 新连接
        if (connfd >= 0) {  // accept 成功
            printf("[2] Acceptor::handleRead() 收到新连接，socket fd = %d\n", connfd);
            if (newConnectionCallback_)  // 如果设置了回调
                newConnectionCallback_(connfd, peerAddr); // 调用回调，把新连接扔给 TcpServer 处理
        } else {  // accept 失败
            // EAGAIN/EWOULDBLOCK 表示已经没有更多连接了，退出循环
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            // 其他错误就直接退出循环，这里不处理（极端情况）
        }
    }
}
