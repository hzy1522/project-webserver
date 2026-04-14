#pragma once
#include <string>
#include <unordered_map>
#include "../net/Buffer.h"

// HTTP 响应对象
class HttpResponse {
public:
    enum StatusCode {
        k200Ok            = 200,
        k301MovePermanent = 301,
        k400BadRequest    = 400,
        k403Forbidden     = 403,
        k404NotFound      = 404,
        k500InternalError = 500,
    };

    explicit HttpResponse(bool keepAlive)
        : statusCode_(k200Ok), keepAlive_(keepAlive), closeConnection_(false)
    {}

    void setStatusCode(StatusCode code)       { statusCode_ = code; }
    void setStatusMessage(const std::string& m) { statusMessage_ = m; }
    void setKeepAlive(bool on)                { keepAlive_ = on; }
    void setCloseConnection(bool on)          { closeConnection_ = on; }
    void setContentType(const std::string& t) { addHeader("Content-Type", t); }

    void addHeader(const std::string& key, const std::string& val) {
        headers_[key] = val;
    }

    void setBody(const std::string& body) { body_ = body; }
    void setBody(std::string&& body)      { body_ = std::move(body); }

    bool  keepAlive()       const { return keepAlive_; }
    bool  closeConnection() const { return closeConnection_; }

    // 将响应序列化到 Buffer
    void appendToBuffer(Buffer* output) const;

    // 快捷方法
    static HttpResponse makeError(StatusCode code, const std::string& msg, bool keepAlive = false);

private:
    static const char* statusMessage(StatusCode code);

    StatusCode   statusCode_;
    std::string  statusMessage_;
    bool         keepAlive_;
    bool         closeConnection_;
    std::unordered_map<std::string, std::string> headers_;
    std::string  body_;
};
