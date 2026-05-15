#include "Router.h"
#include <sstream>

// ── 工具：按 '/' 切割路径 ────────────────────────────────────────
std::vector<std::string> Router::splitPath(const std::string& path) {
    std::vector<std::string> segs;
    std::string seg;
    for (char c : path) {
        if (c == '/') {
            if (!seg.empty()) { segs.push_back(seg); seg.clear(); }
        } else {
            seg += c;
        }
    }
    if (!seg.empty()) segs.push_back(seg);
    return segs;
}

// ── 注册路由 ─────────────────────────────────────────────────────
void Router::add(const std::string& method,
                  const std::string& pattern,
                  Handler h) {
    Route r;
    r.method  = method;
    r.pattern = pattern;
    r.handler = std::move(h);
    r.prefix  = !pattern.empty() && pattern.back() == '*';

    std::string p = r.prefix ? pattern.substr(0, pattern.size()-1) : pattern;
    r.segments = splitPath(p);
    routes_.push_back(std::move(r));
}

// ── 匹配单条路由 ─────────────────────────────────────────────────
bool Router::match(const Route& route,
                    const std::vector<std::string>& reqSegs,
                    Params& params) {
    if (route.prefix) {
        // 前缀匹配：pattern 片段必须是 reqSegs 的前缀
        if (reqSegs.size() < route.segments.size()) return false;
        for (size_t i = 0; i < route.segments.size(); ++i) {
            const auto& ps = route.segments[i];
            if (ps[0] == ':') {
                params[ps.substr(1)] = reqSegs[i];
            } else if (ps != reqSegs[i]) {
                return false;
            }
        }
        return true;
    }

    // 精确匹配：片段数必须相等
    if (route.segments.size() != reqSegs.size()) return false;
    for (size_t i = 0; i < route.segments.size(); ++i) {
        const auto& ps = route.segments[i];
        if (ps[0] == ':') {
            params[ps.substr(1)] = reqSegs[i];  // 捕获路径参数
        } else if (ps != reqSegs[i]) {
            return false;
        }
    }
    return true;
}

// ── 路由分发 ─────────────────────────────────────────────────────
bool Router::dispatch(const HttpRequest& req, HttpResponse* resp) const {
    static const std::unordered_map<HttpRequest::Method, std::string> methodStr = {
        {HttpRequest::kGet,    "GET"},
        {HttpRequest::kPost,   "POST"},
        {HttpRequest::kPut,    "PUT"},
        {HttpRequest::kDelete, "DELETE"},
        {HttpRequest::kHead,   "HEAD"},
    };

    auto mit = methodStr.find(req.method());
    std::string reqMethod = (mit != methodStr.end()) ? mit->second : "";

    auto reqSegs = splitPath(req.path());

    for (const auto& route : routes_) {
        if (route.method != reqMethod) continue;
        Params params;
        if (match(route, reqSegs, params)) {
            printf("[6] Router::dispatch() 匹配到路由: %s\n", route.pattern.c_str());
            route.handler(req, resp, params);
            return true;
        }
    }
    return false;  // 未命中任何路由
}
