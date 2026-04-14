#pragma once
#include "HttpRequest.h"
#include "HttpResponse.h"
#include <functional>
#include <string>
#include <vector>
#include <unordered_map>

// HTTP 路由器
// 支持：
//   精确匹配   GET  /api/hello
//   路径参数   GET  /api/users/:id
//   前缀匹配   GET  /static/*
class Router {
public:
    using Handler  = std::function<void(const HttpRequest&,
                                        HttpResponse*,
                                        const std::unordered_map<std::string,std::string>&)>;
    using Params   = std::unordered_map<std::string, std::string>;

    // 注册路由（方法 + 路径模式 + 处理函数）
    void get   (const std::string& pattern, Handler h) { add("GET",    pattern, std::move(h)); }
    void post  (const std::string& pattern, Handler h) { add("POST",   pattern, std::move(h)); }
    void put   (const std::string& pattern, Handler h) { add("PUT",    pattern, std::move(h)); }
    void del   (const std::string& pattern, Handler h) { add("DELETE", pattern, std::move(h)); }

    // 匹配路由，返回是否命中
    bool dispatch(const HttpRequest& req, HttpResponse* resp) const;

private:
    struct Route {
        std::string              method;
        std::string              pattern;   // 如 "/api/users/:id"
        std::vector<std::string> segments;  // 切割后的 pattern 片段
        bool                     prefix;    // 是否前缀匹配（末尾有 *）
        Handler                  handler;
    };

    void add(const std::string& method, const std::string& pattern, Handler h);

    static std::vector<std::string> splitPath(const std::string& path);
    static bool match(const Route& route,
                      const std::vector<std::string>& reqSegs,
                      Params& params);

    std::vector<Route> routes_;
};
