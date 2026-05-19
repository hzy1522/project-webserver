#include "Buffer.h"
#include <sys/uio.h>
#include <errno.h>
#include <unistd.h>

const char Buffer::kCRLF[] = "\r\n";

ssize_t Buffer::readFd(int fd, int* savedErrno) {
    ssize_t totalRead = 0;
    while (true) {
        // 栈上 64KB 临时缓冲区，减少 read 系统调用次数
        char extrabuf[65536];
        struct iovec vec[2];
        size_t writable = writableBytes();

        vec[0].iov_base = beginWrite();
        vec[0].iov_len  = writable;
        vec[1].iov_base = extrabuf;
        vec[1].iov_len  = sizeof(extrabuf);

        // 若 buf_ 空间足够则只用 1 个 iov
        int iovcnt = (writable < sizeof(extrabuf)) ? 2 : 1;
        ssize_t n  = readv(fd, vec, iovcnt);

        if (n < 0) {
            if (errno == EAGAIN) break;  // ET 模式下读完了
            *savedErrno = errno;
            return totalRead > 0 ? totalRead : -1;
        }
        if (n == 0) break;  // 连接关闭

        totalRead += n;
        if (static_cast<size_t>(n) <= writable) {
            writerIndex_ += n;
        } else {
            writerIndex_ = buf_.size();
            append(extrabuf, n - writable);
        }
    }
    return totalRead;
}
