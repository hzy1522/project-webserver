#include "TcpConnection.h"
#include "EventLoop.h"
#include <unistd.h>
#include <sys/sendfile.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <cerrno>
#include <cassert>

TcpConnection::TcpConnection(EventLoop* loop, int sockfd,
                             const sockaddr_in& localAddr,
                             const sockaddr_in& peerAddr)
    : loop_(loop),
      socket_(sockfd),
      channel_(loop, sockfd),
      state_(kConnecting),
      localAddr_(localAddr),
      peerAddr_(peerAddr)
{
    socket_.setKeepAlive(true);
    socket_.setTcpNoDelay(true);

    channel_.setReadCallback ([this] { handleRead();  });
    channel_.setWriteCallback([this] { handleWrite(); });
    channel_.setCloseCallback([this] { handleClose(); });
    channel_.setErrorCallback([this] { handleError(); });
}

TcpConnection::~TcpConnection() {}

void TcpConnection::connectEstablished() {
    assert(state_ == kConnecting);
    state_ = kConnected;
    channel_.tie(shared_from_this());
    channel_.enableReading();
    if (connectionCallback_) connectionCallback_(shared_from_this());
}

void TcpConnection::connectDestroyed() {
    if (state_ == kConnected) {
        state_ = kDisconnected;
        channel_.disableAll();
        if (connectionCallback_) connectionCallback_(shared_from_this());
    }
    channel_.remove();
}

void TcpConnection::handleRead() {
    int savedErrno = 0;
    ssize_t n = inputBuffer_.readFd(socket_.fd(), &savedErrno);
    if (n > 0) {
        printf("[3] TcpConnection::handleRead() 读到 %zd 字节数据\n", n);
        if (messageCallback_) messageCallback_(shared_from_this(), &inputBuffer_);
    } else if (n == 0) {
        handleClose();
    } else {
        if (savedErrno != EAGAIN) handleError();
    }
}

void TcpConnection::handleWrite() {
    if (!channel_.isWriting()) return;
    ssize_t n = ::write(socket_.fd(),
                        outputBuffer_.peek(),
                        outputBuffer_.readableBytes());
    if (n > 0) {
        printf("[8] TcpConnection::handleWrite() 发送了 %zd 字节响应\n", n);
        outputBuffer_.retrieve(n);
        if (outputBuffer_.readableBytes() == 0) {
            channel_.disableWriting();
            if (writeCompleteCallback_)
                writeCompleteCallback_(shared_from_this());
            if (state_ == kDisconnecting)
                shutdownInLoop();
        }
    }
}

void TcpConnection::handleClose() {
    state_ = kDisconnected;
    channel_.disableAll();
    if (closeCallback_) closeCallback_(shared_from_this());
}

void TcpConnection::handleError() {
    handleClose();
}

void TcpConnection::send(const std::string& msg) {
    send(msg.data(), msg.size());
}

void TcpConnection::send(const char* data, size_t len) {
    if (state_ != kConnected) return;
    loop_->runInLoop([this, d = std::string(data, len)] {
        sendInLoop(d.data(), d.size());
    });
}

void TcpConnection::sendInLoop(const char* data, size_t len) {
    if (state_ == kDisconnected) return;

    ssize_t nwrote   = 0;
    size_t  remaining = len;

    // 若输出缓冲区为空，先直接 write
    if (!channel_.isWriting() && outputBuffer_.readableBytes() == 0) {
        nwrote = ::write(socket_.fd(), data, len);
        if (nwrote < 0) {
            nwrote = 0;
            if (errno != EAGAIN) { handleClose(); return; }
        } else {
            remaining = len - nwrote;
        }
    }

    if (remaining > 0) {
        outputBuffer_.append(data + nwrote, remaining);
        if (!channel_.isWriting())
            channel_.enableWriting();
    } else {
        if (writeCompleteCallback_)
            writeCompleteCallback_(shared_from_this());
    }
}

void TcpConnection::sendFile(const std::string& filePath) {
    if (state_ != kConnected) return;
    loop_->runInLoop([this, filePath] {
        int filefd = ::open(filePath.c_str(), O_RDONLY);
        if (filefd < 0) { handleClose(); return; }
        struct stat st{};
        ::fstat(filefd, &st);
        off_t offset = 0;
        // sendfile 零拷贝发送文件
        while (offset < st.st_size) {
            ssize_t n = ::sendfile(socket_.fd(), filefd, &offset, st.st_size - offset);
            if (n <= 0) { if (errno != EAGAIN) { ::close(filefd); handleClose(); return; } break; }
        }
        ::close(filefd);
        if (writeCompleteCallback_) writeCompleteCallback_(shared_from_this());
    });
}

void TcpConnection::shutdown() {
    if (state_ == kConnected) {
        state_ = kDisconnecting;
        loop_->runInLoop([this] { shutdownInLoop(); });
    }
}

void TcpConnection::shutdownInLoop() {
    if (!channel_.isWriting())
        ::shutdown(socket_.fd(), SHUT_WR);
}
