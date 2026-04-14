#pragma once
#include "../net/TcpServer.h"
#include "../net/TcpConnection.h"
#include "../timer/TimeWheel.h"
#include "../base/Mutex.h"
#include "HttpContext.h"
#include "HttpRequest.h"
#include "HttpResponse.h"
#include "Router.h"
#include <unordered_map>
#include <string>
#include <functional>
#include <thread>
#include <atomic>
#include <sys/timerfd.h>

class EventLoop;

// HttpServer：在 TcpServer 之上封装 HTTP 协议层
// 优先级：动态路由 > 静态文件服务
class HttpServer {
public:
    HttpServer(EventLoop* loop,
               const std::string& ip,
               uint16_t port,
               const std::string& docRoot,
               int threadNum = 0);
    ~HttpServer();

    void start();

    // ── 路由注册（链式风格）──────────────────────────────────────
    HttpServer& get   (const std::string& p, Router::Handler h) { router_.get(p, std::move(h));    return *this; }
    HttpServer& post  (const std::string& p, Router::Handler h) { router_.post(p, std::move(h));   return *this; }
    HttpServer& put   (const std::string& p, Router::Handler h) { router_.put(p, std::move(h));    return *this; }
    HttpServer& del   (const std::string& p, Router::Handler h) { router_.del(p, std::move(h));    return *this; }

    // 公开 serveStaticFile 供路由回调中调用
    void serveStaticFile(const HttpRequest& req, HttpResponse* resp);

private:
    void onConnection(const TcpConnectionPtr& conn);
    void onMessage(const TcpConnectionPtr& conn, Buffer* buf);
    void onWriteComplete(const TcpConnectionPtr& conn);

    void handleRequest(const TcpConnectionPtr& conn, const HttpRequest& req);
    void serveDirectory(const std::string& dirPath,
                        const std::string& urlPath,
                        HttpResponse* resp);

    std::string guessMimeType(const std::string& path) const;

    void startTimerWheel();
    void onTimer();

    static constexpr int kConnectionTimeout = 60;

    EventLoop*  mainLoop_;
    TcpServer   server_;
    std::string docRoot_;
    Router      router_;

    MutexLock                            ctxMutex_;
    std::unordered_map<int, HttpContext> contexts_;

    MutexLock                    twMutex_;
    TimeWheel                    timeWheel_;
    std::unordered_map<int, int> timerIds_;

    int                      timerfd_;
    std::unique_ptr<Channel> timerChannel_;
};
