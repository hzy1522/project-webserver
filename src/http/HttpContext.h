#pragma once
#include "HttpRequest.h"
#include "../net/Buffer.h"

// 基于有限状态机解析 HTTP 请求报文
class HttpContext {
public:
    enum ParseState {
        kExpectRequestLine,
        kExpectHeaders,
        kExpectBody,
        kGotAll,
        kBad
    };

    HttpContext() : state_(kExpectRequestLine) {}

    bool parseRequest(Buffer* buf);

    bool gotAll()  const { return state_ == kGotAll; }
    bool bad()     const { return state_ == kBad; }

    const HttpRequest& request() const { return request_; }
    HttpRequest&       request()       { return request_; }

    void reset() {
        state_   = kExpectRequestLine;
        request_ = HttpRequest{};
    }

private:
    bool processRequestLine(const char* begin, const char* end);
    bool processHeader(const char* begin, const char* end);

    ParseState   state_;
    HttpRequest  request_;
    int          contentLength_ = 0;
};
