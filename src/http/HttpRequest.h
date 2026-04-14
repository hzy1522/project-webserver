#pragma once
#include <string>
#include <unordered_map>

// HTTP 请求对象
class HttpRequest {
public:
    enum Method    { kInvalid, kGet, kPost, kHead, kPut, kDelete };
    enum Version   { kUnknown, kHttp10, kHttp11 };

    HttpRequest() : method_(kInvalid), version_(kUnknown) {}

    void setMethod(const char* start, const char* end) {
        std::string m(start, end);
        if      (m == "GET")    method_ = kGet;
        else if (m == "POST")   method_ = kPost;
        else if (m == "HEAD")   method_ = kHead;
        else if (m == "PUT")    method_ = kPut;
        else if (m == "DELETE") method_ = kDelete;
        else                    method_ = kInvalid;
    }

    void setVersion(Version v) { version_ = v; }

    void setPath(const char* start, const char* end) {
        path_.assign(start, end);
    }

    void setQuery(const char* start, const char* end) {
        query_.assign(start, end);
    }

    void addHeader(const char* start, const char* colon, const char* end) {
        std::string key(start, colon);
        ++colon;
        while (colon < end && *colon == ' ') ++colon;
        while (end > colon && *(end-1) == ' ') --end;
        headers_[key] = std::string(colon, end);
    }

    void setBody(const char* start, size_t len) {
        body_.assign(start, len);
    }

    Method      method()  const { return method_; }
    Version     version() const { return version_; }
    const std::string& path()  const { return path_;  }
    const std::string& query() const { return query_; }
    const std::string& body()  const { return body_;  }

    std::string getHeader(const std::string& field) const {
        auto it = headers_.find(field);
        return it != headers_.end() ? it->second : "";
    }

    const std::unordered_map<std::string, std::string>& headers() const {
        return headers_;
    }

    bool keepAlive() const {
        if (version_ == kHttp11) {
            return getHeader("Connection") != "close";
        }
        return getHeader("Connection") == "Keep-Alive";
    }

private:
    Method      method_;
    Version     version_;
    std::string path_;
    std::string query_;
    std::string body_;
    std::unordered_map<std::string, std::string> headers_;
};
