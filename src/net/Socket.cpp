#include "Socket.h"           // 当前类头文件
#include <unistd.h>          // close 系统调用
#include <fcntl.h>           // fcntl 设置文件状态标志（O_NONBLOCK）
#include <netinet/tcp.h>     // TCP_NODELAY 选项
#include <arpa/inet.h>       // htons, inet_pton 地址转换
#include <cstring>           // 内存操作
#include <stdexcept>         // std::runtime_error 异常
#include <cerrno>            // errno 错误码

// 析构函数：RAII 自动关闭 socket
// 对象销毁时自动 close 文件描述符，不会泄漏
Socket::~Socket() {
    ::close(sockfd_);  // 全局作用域的 close，避免和其他名字冲突
}

// bind 绑定地址
void Socket::bindAddress(const sockaddr_in& addr) {
    if (::bind(sockfd_, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) < 0)
        throw std::runtime_error("bind failed");
}

// listen 开始监听
// SOMAXCONN 是系统建议的最大已连接队列长度，一般是 128
void Socket::listen() {
    if (::listen(sockfd_, SOMAXCONN) < 0)
        throw std::runtime_error("listen failed");
}

// accept 接受新连接
// 使用 accept4 直接设置新连接为非阻塞 + close-on-exec，不用后续再 fcntl
int Socket::accept(sockaddr_in* peerAddr) {
    socklen_t len = sizeof(*peerAddr);
    int connfd = ::accept4(sockfd_,
                           reinterpret_cast<sockaddr*>(peerAddr), &len,
                           SOCK_NONBLOCK | SOCK_CLOEXEC);  // 直接设置 flags
    return connfd;
}

// 设置 SO_REUSEADDR —— 允许地址复用，解决 TIME_WAIT 重启端口占用问题
void Socket::setReuseAddr(bool on) {
    int opt = on ? 1 : 0;
    ::setsockopt(sockfd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
}

// 设置 SO_REUSEPORT —— 允许端口复用，多个 socket 绑同一个端口
void Socket::setReusePort(bool on) {
    int opt = on ? 1 : 0;
    ::setsockopt(sockfd_, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));
}

// 设置 TCP_NODELAY —— 关闭 Nagle 算法
// Nagle 会把小包攒起来一起发，减少包数量但增加延迟，Web 服务器需要低延迟所以关掉
void Socket::setTcpNoDelay(bool on) {
    int opt = on ? 1 : 0;
    ::setsockopt(sockfd_, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));
}

// 设置 SO_KEEPALIVE —— 开启 TCP 保活
// 定期发送探测包，检测对端是否已经挂掉，及时清理死连接
void Socket::setKeepAlive(bool on) {
    int opt = on ? 1 : 0;
    ::setsockopt(sockfd_, SOL_SOCKET, SO_KEEPALIVE, &opt, sizeof(opt));
}

// 设置 socket 为非阻塞模式
void Socket::setNonBlocking() {
    int flags = ::fcntl(sockfd_, F_GETFL, 0);               // 获取当前 flags
    ::fcntl(sockfd_, F_SETFL, flags | O_NONBLOCK | O_CLOEXEC);  // 加上非阻塞和 close-on-exec
}

// 创建一个新的非阻塞 TCP socket
// 创建时就指定 SOCK_NONBLOCK | SOCK_CLOEXEC，一步到位
int Socket::createNonblockingSocket() {
    int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, IPPROTO_TCP);
    if (fd < 0) throw std::runtime_error("socket create failed");
    return fd;
}

// 根据 ip 字符串和端口号构造 sockaddr_in 地址结构
// 处理字节序转换：主机字节序 → 网络字节序（大端）
sockaddr_in Socket::makeAddress(const std::string& ip, uint16_t port) {
    sockaddr_in addr{};             // 零初始化
    addr.sin_family = AF_INET;      // IPv4
    addr.sin_port   = htons(port);  // port 从主机字节序转网络字节序
    if (ip.empty())
        addr.sin_addr.s_addr = htonl(INADDR_ANY);  // 监听所有网卡地址
    else
        ::inet_pton(AF_INET, ip.c_str(), &addr.sin_addr);  // 字符串转二进制 IP
    return addr;
}
