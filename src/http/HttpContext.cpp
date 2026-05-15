#include "HttpContext.h"
#include "Codec.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>

// ── 请求行解析：GET /path?query HTTP/1.1 ──────────────────────────
bool HttpContext::processRequestLine(const char* begin, const char* end) {
    const char* space = std::find(begin, end, ' ');
    if (space == end) return false;

    request_.setMethod(begin, space);
    if (request_.method() == HttpRequest::kInvalid) return false;

    begin = space + 1;
    space = std::find(begin, end, ' ');
    if (space == end) return false;

    // 路径含 ? 时分离 query
    const char* question = std::find(begin, space, '?');
    std::string rawPath(begin, question);
    std::string decodedPath = UrlCodec::decode(rawPath);   // 汉字路径还原
    std::string safePath    = UrlCodec::sanitizePath(decodedPath);
    request_.setPath(safePath.data(), safePath.data() + safePath.size());

    if (question != space)
        request_.setQuery(question + 1, space);

    begin = space + 1;
    if      (std::strncmp(begin, "HTTP/1.1", 8) == 0) request_.setVersion(HttpRequest::kHttp11);
    else if (std::strncmp(begin, "HTTP/1.0", 8) == 0) request_.setVersion(HttpRequest::kHttp10);
    else return false;

    return true;
}

// ── 头部行解析（空行 begin==end 表示头部结束）────────────────────
bool HttpContext::processHeader(const char* begin, const char* end) {
    if (begin == end) return true;   // 空行 -> 头部结束信号

    const char* colon = std::find(begin, end, ':');
    if (colon == end) return false;

    request_.addHeader(begin, colon, end);

    // 提取 Content-Length
    std::string key(begin, colon);
    if (key == "Content-Length") {
        const char* v = colon + 1;
        while (v < end && *v == ' ') ++v;
        try { contentLength_ = std::stoi(std::string(v, end)); }
        catch (...) { return false; }
    }
    return true;
}

// ── 主驱动：逐行喂给状态机 ───────────────────────────────────────
bool HttpContext::parseRequest(Buffer* buf) {
    while (true) {
        if (state_ == kExpectRequestLine) {
            printf("[4] HttpContext::parseRequest() 开始解析请求行\n");
            const char* crlf = buf->findCRLF();
            if (!crlf) break;                               // 数据不完整
            bool ok = processRequestLine(buf->peek(), crlf);
            buf->retrieve(crlf + 2 - buf->peek());
            if (!ok) { state_ = kBad; return false; }
            state_ = kExpectHeaders;

        } else if (state_ == kExpectHeaders) {
            const char* crlf = buf->findCRLF();
            if (!crlf) break;

            const char* lineStart = buf->peek();
            bool emptyLine = (lineStart == crlf);           // 空行 -> 头部结束
            bool ok = processHeader(lineStart, crlf);
            buf->retrieve(crlf + 2 - lineStart);
            if (!ok) { state_ = kBad; return false; }

            if (emptyLine) {
                state_ = (contentLength_ > 0) ? kExpectBody : kGotAll;
            }

        } else if (state_ == kExpectBody) {
            if (static_cast<int>(buf->readableBytes()) < contentLength_)
                break;                                      // 数据不完整
            request_.setBody(buf->peek(), contentLength_);
            buf->retrieve(contentLength_);
            state_ = kGotAll;

        } else {
            break;
        }
    }
    return !bad();
}
