#pragma once
#include <vector>
#include <string>
#include <cstring>
#include <algorithm>
#include <cassert>

// 应用层读写缓冲区（环形 + 动态扩容）
// +---------------+------------------+------------------+
// | prependable   |    readable      |    writable      |
// +---------------+------------------+------------------+
// 0          readerIndex       writerIndex           size
class Buffer {
public:
    static constexpr size_t kCheapPrepend  = 8;
    static constexpr size_t kInitialSize   = 1024;

    explicit Buffer(size_t initSize = kInitialSize)
        : buf_(kCheapPrepend + initSize),
          readerIndex_(kCheapPrepend),
          writerIndex_(kCheapPrepend)
    {}

    size_t readableBytes()  const { return writerIndex_ - readerIndex_; }
    size_t writableBytes()  const { return buf_.size() - writerIndex_; }
    size_t prependableBytes() const { return readerIndex_; }

    const char* peek()  const { return begin() + readerIndex_; }
    const char* beginWrite() const { return begin() + writerIndex_; }
    char*       beginWrite()       { return begin() + writerIndex_; }

    void hasWritten(size_t n) { writerIndex_ += n; }

    // 从可读区取出 n 字节
    void retrieve(size_t n) {
        assert(n <= readableBytes());
        if (n < readableBytes())
            readerIndex_ += n;
        else
            retrieveAll();
    }

    void retrieveAll() {
        readerIndex_ = kCheapPrepend;
        writerIndex_ = kCheapPrepend;
    }

    std::string retrieveAsString(size_t n) {
        assert(n <= readableBytes());
        std::string result(peek(), n);
        retrieve(n);
        return result;
    }

    std::string retrieveAllAsString() {
        return retrieveAsString(readableBytes());
    }

    void append(const char* data, size_t len) {
        ensureWritableBytes(len);
        std::copy(data, data + len, beginWrite());
        hasWritten(len);
    }

    void append(const std::string& s) { append(s.data(), s.size()); }

    void prepend(const void* data, size_t len) {
        assert(len <= prependableBytes());
        readerIndex_ -= len;
        std::memcpy(begin() + readerIndex_, data, len);
    }

    // 在 buf_ 中查找 "\r\n"
    const char* findCRLF() const {
        const char* crlf = std::search(peek(), beginWrite(), kCRLF, kCRLF + 2);
        return crlf == beginWrite() ? nullptr : crlf;
    }

    const char* findCRLF(const char* start) const {
        assert(start >= peek() && start <= beginWrite());
        const char* crlf = std::search(start, beginWrite(), kCRLF, kCRLF + 2);
        return crlf == beginWrite() ? nullptr : crlf;
    }

    // 使用 readv 从 fd 读数据（减少系统调用）
    ssize_t readFd(int fd, int* savedErrno);

private:
    void ensureWritableBytes(size_t len) {
        if (writableBytes() >= len) return;
        // 先整理空间，若还不够则扩容
        if (writableBytes() + prependableBytes() >= len + kCheapPrepend) {
            size_t readable = readableBytes();
            std::copy(begin() + readerIndex_, begin() + writerIndex_,
                      begin() + kCheapPrepend);
            readerIndex_ = kCheapPrepend;
            writerIndex_ = readerIndex_ + readable;
        } else {
            buf_.resize(writerIndex_ + len);
        }
    }

    char* begin() { return buf_.data(); }
    const char* begin() const { return buf_.data(); }

    std::vector<char> buf_;
    size_t            readerIndex_;
    size_t            writerIndex_;

    static const char kCRLF[];
};
