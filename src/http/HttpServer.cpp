#include "HttpServer.h"
#include "Codec.h"
#include "../net/EventLoop.h"
#include "../net/Channel.h"
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <dirent.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
#include <cstring>
#include <sstream>
#include <algorithm>

// ── 构造/析构 ────────────────────────────────────────────────────
HttpServer::HttpServer(EventLoop* loop,
                       const std::string& ip,
                       uint16_t port,
                       const std::string& docRoot,
                       int threadNum)
    : mainLoop_(loop),
      server_(loop, ip, port, threadNum),
      docRoot_(docRoot),
      timerfd_(-1)
{
    server_.setConnectionCallback(
        [this](const TcpConnectionPtr& c) { onConnection(c); });
    server_.setMessageCallback(
        [this](const TcpConnectionPtr& c, Buffer* b) { onMessage(c, b); });
    server_.setWriteCompleteCallback(
        [this](const TcpConnectionPtr& c) { onWriteComplete(c); });
}

HttpServer::~HttpServer() {
    if (timerfd_ >= 0) {
        timerChannel_->disableAll();
        timerChannel_->remove();
        ::close(timerfd_);
    }
}

void HttpServer::start() {
    startTimerWheel();
    server_.start();
}

// ── 时间轮定时器 ──────────────────────────────────────────────────
void HttpServer::startTimerWheel() {
    timerfd_ = ::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (timerfd_ < 0) return;

    itimerspec ts{};
    ts.it_interval.tv_sec = 1;
    ts.it_value.tv_sec    = 1;
    ::timerfd_settime(timerfd_, 0, &ts, nullptr);

    timerChannel_ = std::make_unique<Channel>(mainLoop_, timerfd_);
    timerChannel_->setReadCallback([this] { onTimer(); });
    timerChannel_->enableReading();
}

void HttpServer::onTimer() {
    {
        MutexLockGuard lock(twMutex_);
        timeWheel_.tick();
    }
    uint64_t exp;
    ::read(timerfd_, &exp, sizeof(exp));
}

// ── 连接事件 ─────────────────────────────────────────────────────
void HttpServer::onConnection(const TcpConnectionPtr& conn) {
    int fd = conn->fd();
    if (conn->connected()) {
        { MutexLockGuard lock(ctxMutex_); contexts_.emplace(fd, HttpContext{}); }
        {
            MutexLockGuard lock(twMutex_);
            timerIds_[fd] = timeWheel_.addTimer(kConnectionTimeout,
                [conn] { if (conn->connected()) conn->shutdown(); });
        }
    } else {
        { MutexLockGuard lock(ctxMutex_); contexts_.erase(fd); }
        {
            MutexLockGuard lock(twMutex_);
            auto it = timerIds_.find(fd);
            if (it != timerIds_.end()) {
                timeWheel_.cancelTimer(it->second);
                timerIds_.erase(it);
            }
        }
    }
}

// ── 消息到来（驱动状态机）────────────────────────────────────────
void HttpServer::onMessage(const TcpConnectionPtr& conn, Buffer* buf) {
    int fd = conn->fd();

    // 刷新时间轮（活跃连接续期）
    {
        MutexLockGuard lock(twMutex_);
        auto tidIt = timerIds_.find(fd);
        if (tidIt != timerIds_.end()) {
            timeWheel_.cancelTimer(tidIt->second);
            timerIds_[fd] = timeWheel_.addTimer(kConnectionTimeout,
                [conn] { if (conn->connected()) conn->shutdown(); });
        }
    }

    MutexLockGuard lock(ctxMutex_);
    auto it = contexts_.find(fd);
    if (it == contexts_.end()) return;
    HttpContext& ctx = it->second;

    while (buf->readableBytes() > 0) {
        if (!ctx.parseRequest(buf)) {
            auto resp = HttpResponse::makeError(
                HttpResponse::k400BadRequest, "Bad Request", false);
            Buffer out;
            resp.appendToBuffer(&out);
            conn->send(out.retrieveAllAsString());
            conn->shutdown();
            return;
        }
        if (ctx.gotAll()) {
            handleRequest(conn, ctx.request());
            ctx.reset();
        } else {
            break;
        }
    }
}

void HttpServer::onWriteComplete(const TcpConnectionPtr& /*conn*/) {}

// ── HTTP 请求处理（路由优先，静态文件兜底）───────────────────────
static const char* methodToStr(HttpRequest::Method m) {
    switch(m) {
        case HttpRequest::kGet:    return "GET";
        case HttpRequest::kPost:  return "POST";
        case HttpRequest::kPut:   return "PUT";
        case HttpRequest::kDelete: return "DELETE";
        case HttpRequest::kHead:  return "HEAD";
        default: return "UNKNOWN";
    }
}

void HttpServer::handleRequest(const TcpConnectionPtr& conn,
                                const HttpRequest& req) {
    printf("[5] HttpServer::handleRequest() %s %s\n", methodToStr(req.method()), req.path().c_str());
    bool keepAlive = req.keepAlive();
    HttpResponse resp(keepAlive);

    // 1. 先走动态路由
    bool matched = router_.dispatch(req, &resp);

    // 2. 未命中路由，走静态文件服务
    if (!matched) {
        serveStaticFile(req, &resp);
    }

    Buffer out;
    resp.appendToBuffer(&out);
    conn->send(out.retrieveAllAsString());

    if (!keepAlive) conn->shutdown();
}

// ── 静态文件服务 ──────────────────────────────────────────────────
void HttpServer::serveStaticFile(const HttpRequest& req, HttpResponse* resp) {
    std::string path = docRoot_ + req.path();
    if (path.back() == '/') path += "index.html";

    struct stat st{};
    if (::stat(path.c_str(), &st) < 0) {
        *resp = HttpResponse::makeError(HttpResponse::k404NotFound,
                                        "File not found", resp->keepAlive());
        return;
    }

    if (S_ISDIR(st.st_mode)) {
        serveDirectory(path, req.path(), resp);
        return;
    }

    if (!(st.st_mode & S_IRUSR)) {
        *resp = HttpResponse::makeError(HttpResponse::k403Forbidden,
                                        "Permission denied", resp->keepAlive());
        return;
    }

    int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) {
        *resp = HttpResponse::makeError(HttpResponse::k500InternalError,
                                        "Cannot open file", resp->keepAlive());
        return;
    }

    std::string body(st.st_size, '\0');
    ssize_t n = ::read(fd, body.data(), st.st_size);
    ::close(fd);
    if (n < 0) {
        *resp = HttpResponse::makeError(HttpResponse::k500InternalError,
                                        "Read error", resp->keepAlive());
        return;
    }
    body.resize(n);

    resp->setStatusCode(HttpResponse::k200Ok);
    resp->setContentType(guessMimeType(path));
    resp->setBody(std::move(body));
}

// ── 目录列表 ─────────────────────────────────────────────────────
void HttpServer::serveDirectory(const std::string& dirPath,
                                  const std::string& urlPath,
                                  HttpResponse* resp) {
    DIR* dir = ::opendir(dirPath.c_str());
    if (!dir) {
        *resp = HttpResponse::makeError(HttpResponse::k403Forbidden,
                                        "Cannot open directory", resp->keepAlive());
        return;
    }

    std::ostringstream html;
    html << "<html><head><meta charset=\"utf-8\"><title>目录列表</title></head><body>"
         << "<h2>目录：" << urlPath << "</h2><ul>\n";

    struct dirent* entry;
    std::vector<std::string> names;
    while ((entry = ::readdir(dir)) != nullptr)
        names.push_back(entry->d_name);
    ::closedir(dir);
    std::sort(names.begin(), names.end());

    for (auto& name : names) {
        std::string href = urlPath;
        if (href.back() != '/') href += '/';
        href += UrlCodec::encode(name);
        html << "<li><a href=\"" << href << "\">" << name << "</a></li>\n";
    }
    html << "</ul></body></html>";

    resp->setStatusCode(HttpResponse::k200Ok);
    resp->setContentType("text/html; charset=utf-8");
    resp->setBody(html.str());
}

// ── MIME 类型 ────────────────────────────────────────────────────
std::string HttpServer::guessMimeType(const std::string& path) const {
    auto dot = path.rfind('.');
    if (dot == std::string::npos) return "application/octet-stream";
    std::string ext = path.substr(dot + 1);
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

    static const std::unordered_map<std::string, std::string> types = {
        {"html","text/html; charset=utf-8"}, {"htm","text/html; charset=utf-8"},
        {"css","text/css"}, {"js","application/javascript"},
        {"json","application/json"}, {"txt","text/plain; charset=utf-8"},
        {"xml","application/xml"}, {"png","image/png"},
        {"jpg","image/jpeg"}, {"jpeg","image/jpeg"}, {"gif","image/gif"},
        {"svg","image/svg+xml"}, {"ico","image/x-icon"},
        {"mp4","video/mp4"}, {"webm","video/webm"}, {"mp3","audio/mpeg"},
        {"pdf","application/pdf"}, {"zip","application/zip"}, {"gz","application/gzip"},
    };

    auto it = types.find(ext);
    return it != types.end() ? it->second : "application/octet-stream";
}
