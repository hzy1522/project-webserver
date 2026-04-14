#include "HttpResponse.h"
#include <string>
#include <sstream>

const char* HttpResponse::statusMessage(StatusCode code) {
    switch (code) {
        case k200Ok:            return "OK";
        case k301MovePermanent: return "Moved Permanently";
        case k400BadRequest:    return "Bad Request";
        case k403Forbidden:     return "Forbidden";
        case k404NotFound:      return "Not Found";
        case k500InternalError: return "Internal Server Error";
        default:                return "Unknown";
    }
}

void HttpResponse::appendToBuffer(Buffer* output) const {
    std::string buf;
    buf.reserve(1024);

    // 状态行
    buf += "HTTP/1.1 ";
    buf += std::to_string(static_cast<int>(statusCode_));
    buf += ' ';
    buf += statusMessage_.empty() ? statusMessage(statusCode_) : statusMessage_;
    buf += "\r\n";

    // Connection 头
    buf += keepAlive_ ? "Connection: keep-alive\r\n"
                      : "Connection: close\r\n";

    // Content-Length
    buf += "Content-Length: ";
    buf += std::to_string(body_.size());
    buf += "\r\n";

    // 其他 headers
    for (auto& [k, v] : headers_) {
        buf += k; buf += ": "; buf += v; buf += "\r\n";
    }

    buf += "\r\n";  // 空行分隔头部和正文
    buf += body_;

    output->append(buf);
}

HttpResponse HttpResponse::makeError(StatusCode code, const std::string& msg, bool keepAlive) {
    HttpResponse resp(keepAlive);
    resp.setStatusCode(code);
    resp.setContentType("text/html; charset=utf-8");
    std::string body = "<html><body><h1>";
    body += std::to_string(static_cast<int>(code));
    body += " ";
    body += statusMessage(code);
    body += "</h1><p>";
    body += msg;
    body += "</p></body></html>";
    resp.setBody(std::move(body));
    return resp;
}
