#pragma once                         // 头文件卫士，防止重复包含
#include <netinet/in.h>               // sockaddr_in 地址结构定义
#include <string>                     // std::string

// RAII 封装 socket 文件描述符
// 构造时持有 fd，析构时自动 close(fd)，防止资源泄漏
class Socket {
public:
    // 构造函数：用已有的 fd 构造 Socket
    // explicit 防止隐式类型转换
    explicit Socket(int sockfd) : sockfd_(sockfd) {}
    // 析构函数：自动 close socket，RAII 思想
    ~Socket();

    // 获取内部的文件描述符
    int  fd() const { return sockfd_; }

    // bind 绑定地址
    void bindAddress(const sockaddr_in& addr);
    // listen 开始监听
    void listen();
    // accept 接受新连接，返回 client fd，peerAddr 填对端地址
    int  accept(sockaddr_in* peerAddr);

    // 设置 SO_REUSEADDR —— 地址复用，解决 TIME_WAIT 端口不能立即重用问题
    void setReuseAddr(bool on);
    // 设置 SO_REUSEPORT —— 端口复用，多个 socket 可以绑同一个端口
    void setReusePort(bool on);
    // 设置 TCP_NODELAY —— 关闭 Nagle 算法，降低延迟，小包也立刻发送
    void setTcpNoDelay(bool on);
    // 设置 SO_KEEPALIVE —— TCP 保活，定期探测死连接
    void setKeepAlive(bool on);
    // 设置 socket 为非阻塞模式
    void setNonBlocking();

    // 创建一个非阻塞的监听 socket
    static int createNonblockingSocket();
    // 根据 ip 和 port 构造 sockaddr_in 地址结构
    static sockaddr_in makeAddress(const std::string& ip, uint16_t port);

private:
    int sockfd_;  // 持有的 socket 文件描述符
};
