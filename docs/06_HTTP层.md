# 第6章 HTTP 层

> HTTP 层负责将 TCP 字节流"翻译"成有意义的 HTTP 请求，然后找到文件发给客户端。
> 核心难点：如何健壮地解析可能分多次到来的 HTTP 报文。

---

## 6.1 HTTP 层组件总览

```
┌─────────────────────────────────────────────────┐
│                  HttpServer                     │
│   • 连接事件处理（onConnection）                 │
│   • 消息处理（onMessage → 驱动状态机）           │
│   • 静态文件服务（serveStaticFile）              │
│   • 目录列表生成（serveDirectory）               │
│   • 时间轮集成（踢除不活跃连接）                 │
└──────────┬──────────────┬───────────────────────┘
           │              │
     ┌─────▼─────┐  ┌─────▼──────┐
     │HttpContext│  │HttpResponse│
     │           │  │            │
     │ 状态机    │  │ 响应序列化 │
     │ 解析请求  │  │ 到 Buffer  │
     └─────┬─────┘  └────────────┘
           │
     ┌─────▼─────┐        ┌──────────┐
     │HttpRequest│        │  Codec   │
     │           │        │          │
     │ 请求数据  │        │ URL 编解码│
     │ 结构体    │        │ 中文支持  │
     └───────────┘        └──────────┘
```

---

## 6.2 HttpRequest — 请求数据结构

```cpp
class HttpRequest {
    Method  method_;   // GET / POST / HEAD / PUT / DELETE
    Version version_;  // HTTP/1.0 or HTTP/1.1
    string  path_;     // URL 路径（已 URL 解码，如 "/中文目录/文件.txt"）
    string  query_;    // 查询参数（如 "name=foo&age=18"）
    string  body_;     // 请求正文（POST 数据）
    unordered_map<string, string> headers_;  // 头部字段
};

// 常用方法
bool keepAlive() const {
    if (version_ == kHttp11)
        return getHeader("Connection") != "close";  // HTTP/1.1 默认 keep-alive
    return getHeader("Connection") == "Keep-Alive";
}
```

---

## 6.3 HttpContext — 状态机解析器（最重要）

### 6.3.1 为什么需要状态机？

**问题：** TCP 是字节流协议，不保证一次收到完整的 HTTP 请求。

以下都是合法情况：
```
// 情况1：一次收到完整请求（简单）
"GET /index.html HTTP/1.1\r\nHost: ...\r\n\r\n"

// 情况2：请求被分成两段到来
第一次收到："GET /index.html HTTP"
第二次收到:"/1.1\r\nHost: ...\r\n\r\n"

// 情况3：一次收到多个请求（HTTP/1.1 管线化）
"GET /a.html HTTP/1.1\r\n...\r\n\r\nGET /b.html HTTP/1.1\r\n...\r\n\r\n"
```

**状态机** 可以在任何位置暂停（等待更多数据），也可以继续（有新数据来了）。

### 6.3.2 状态机的 4 个状态

```
kExpectRequestLine  ──► 等待解析请求行
         │
         ▼（解析成功）
kExpectHeaders      ──► 逐行解析头部
         │
         ▼（遇到空行）
kExpectBody         ──► 读取请求正文（Content-Length 字节）
         │
         ▼（读完）
kGotAll             ──► 解析完成！可以处理请求了
```

另外还有 `kBad`：解析失败，返回 400 错误。

### 6.3.3 完整解析流程代码解读

```cpp
bool HttpContext::parseRequest(Buffer* buf) {
    while (true) {

        // ━━━━ 状态1：解析请求行 ━━━━
        if (state_ == kExpectRequestLine) {
            const char* crlf = buf->findCRLF();  // 找 \r\n
            if (!crlf) break;  // 数据不完整，等下次

            // "GET /index.html HTTP/1.1"
            bool ok = processRequestLine(buf->peek(), crlf);
            buf->retrieve(crlf + 2 - buf->peek());  // 消费这一行

            if (!ok) { state_ = kBad; return false; }
            state_ = kExpectHeaders;  // 进入下一状态

        // ━━━━ 状态2：解析头部行 ━━━━
        } else if (state_ == kExpectHeaders) {
            const char* crlf = buf->findCRLF();
            if (!crlf) break;

            bool emptyLine = (buf->peek() == crlf);  // 空行 = 头部结束
            processHeader(buf->peek(), crlf);
            buf->retrieve(crlf + 2 - buf->peek());

            if (emptyLine) {
                // 头部解析完毕
                state_ = (contentLength_ > 0) ? kExpectBody : kGotAll;
            }

        // ━━━━ 状态3：读取请求正文 ━━━━
        } else if (state_ == kExpectBody) {
            if (buf->readableBytes() < contentLength_)
                break;  // 正文还没收完，等下次

            request_.setBody(buf->peek(), contentLength_);
            buf->retrieve(contentLength_);
            state_ = kGotAll;

        } else {
            break;  // kGotAll 或 kBad
        }
    }
    return !bad();
}
```

### 6.3.4 解析请求行详解

```cpp
bool HttpContext::processRequestLine(const char* begin, const char* end) {
    // 输入: "GET /中文路径/file.txt HTTP/1.1"
    //         ↑   ↑                 ↑
    //       method  path          version

    // 1. 找方法
    const char* space = find(begin, end, ' ');
    request_.setMethod(begin, space);   // "GET"

    // 2. 找路径（可能包含查询参数）
    begin = space + 1;
    space = find(begin, end, ' ');

    const char* question = find(begin, space, '?');
    // "/search?q=hello" → path="/search", query="q=hello"

    // 3. URL 解码（中文路径还原）
    string rawPath(begin, question);
    string decoded = UrlCodec::decode(rawPath);  // "/中文路径/file.txt"
    string safe    = UrlCodec::sanitizePath(decoded);  // 防目录穿越

    request_.setPath(safe.data(), safe.data() + safe.size());

    // 4. 解析版本
    begin = space + 1;
    // "HTTP/1.1" or "HTTP/1.0"
    if (strncmp(begin, "HTTP/1.1", 8) == 0)
        request_.setVersion(HttpRequest::kHttp11);
    ...
}
```

---

## 6.4 Codec.h — URL 编解码（中文支持）

### 6.4.1 为什么中文需要编码？

HTTP 规范规定 URL 只能包含 ASCII 字符。中文字符（UTF-8 编码，每个汉字 3 字节）必须转成 `%XX%XX%XX` 格式：

```
"中" 的 UTF-8 编码：0xE4 0xB8 0xAD
→ URL 编码后：%E4%B8%AD

"文件.txt" → "%E6%96%87%E4%BB%B6.txt"

"/中文目录/" → "/%E4%B8%AD%E6%96%87%E7%9B%AE%E5%BD%95/"
```

### 6.4.2 URL 解码实现

```cpp
static string decode(const string& src) {
    string result;
    for (size_t i = 0; i < src.size(); ++i) {
        if (src[i] == '+') {
            result += ' ';  // + 表示空格（表单提交格式）

        } else if (src[i] == '%'
                   && i+2 < src.size()
                   && isxdigit(src[i+1])
                   && isxdigit(src[i+2])) {

            // %E4 → 解析十六进制 → 字节 0xE4
            int hi = hexVal(src[i+1]);  // 'E' → 14
            int lo = hexVal(src[i+2]);  // '4' → 4
            result += char((hi << 4) | lo);  // 0xE4
            i += 2;  // 跳过后两位

        } else {
            result += src[i];  // 普通 ASCII 字符直接保留
        }
    }
    return result;
    // 解码后的 result 是 UTF-8 字节序列，可直接当文件路径用
}
```

### 6.4.3 目录穿越防护

恶意请求：`GET /../../etc/passwd HTTP/1.1`

如果直接拼接路径：`docRoot + "/../../../etc/passwd"` → 泄露系统文件！

```cpp
static string sanitizePath(const string& path) {
    string result;
    for (size_t i = 0; i < path.size(); ++i) {
        if (path[i] == '.' && i+1 < path.size() && path[i+1] == '.') {
            ++i;   // 跳过 ".."，不允许向上跳目录
            continue;
        }
        result += path[i];
    }
    // 再合并多余的斜杠
    ...
    return result;
}
```

---

## 6.5 HttpResponse — 响应生成

### 6.5.1 状态码和工厂方法

```cpp
// 快捷生成错误响应
static HttpResponse makeError(StatusCode code, const string& msg, bool keepAlive) {
    HttpResponse resp(keepAlive);
    resp.setStatusCode(code);           // 如 k404NotFound
    resp.setContentType("text/html; charset=utf-8");

    string body = "<html><body><h1>404 Not Found</h1><p>" + msg + "</p></body></html>";
    resp.setBody(move(body));
    return resp;
}
```

### 6.5.2 序列化到 Buffer

```cpp
void HttpResponse::appendToBuffer(Buffer* output) const {
    string buf;

    // 状态行
    buf += "HTTP/1.1 200 OK\r\n";

    // Connection 头
    buf += keepAlive_ ? "Connection: keep-alive\r\n"
                      : "Connection: close\r\n";

    // Content-Length（浏览器需要知道正文有多长）
    buf += "Content-Length: " + to_string(body_.size()) + "\r\n";

    // 其他头部
    for (auto& [k, v] : headers_)
        buf += k + ": " + v + "\r\n";

    buf += "\r\n";   // 空行，分隔头部和正文
    buf += body_;    // 正文

    output->append(buf);
}
```

---

## 6.6 HttpServer — 静态文件服务

### 6.6.1 MIME 类型自动推断

根据文件扩展名决定 `Content-Type`，浏览器才能正确处理文件：

```cpp
string guessMimeType(const string& path) {
    string ext = path.substr(path.rfind('.') + 1);  // "mp4"

    static const unordered_map<string, string> types = {
        {"html", "text/html; charset=utf-8"},
        {"css",  "text/css"},
        {"js",   "application/javascript"},
        {"png",  "image/png"},
        {"jpg",  "image/jpeg"},
        {"mp4",  "video/mp4"},     // 视频
        {"mp3",  "audio/mpeg"},    // 音频
        {"pdf",  "application/pdf"},
        ...
    };
    auto it = types.find(ext);
    return it != types.end() ? it->second : "application/octet-stream";
    //                                        ↑ 未知类型：让浏览器下载
}
```

### 6.6.2 静态文件服务流程

```cpp
void HttpServer::serveStaticFile(const TcpConnectionPtr& conn,
                                 const HttpRequest& req,
                                 HttpResponse* resp)
{
    // 1. 拼接文件路径
    string path = docRoot_ + req.path();
    if (path.back() == '/') path += "index.html";  // 目录默认访问 index.html

    // 2. 检查文件是否存在
    struct stat st;
    if (stat(path.c_str(), &st) < 0) {
        *resp = HttpResponse::makeError(k404NotFound, "File not found");
        return;
    }

    // 3. 如果是目录，生成目录列表
    if (S_ISDIR(st.st_mode)) {
        serveDirectory(conn, path, req.path(), resp);
        return;
    }

    // 4. 检查读权限
    if (!(st.st_mode & S_IRUSR)) {
        *resp = HttpResponse::makeError(k403Forbidden, "Permission denied");
        return;
    }

    // 5. 读取文件内容
    int fd = open(path.c_str(), O_RDONLY);
    string body(st.st_size, '\0');
    read(fd, body.data(), st.st_size);
    close(fd);

    // 6. 设置响应
    resp->setStatusCode(k200Ok);
    resp->setContentType(guessMimeType(path));  // 自动推断类型
    resp->setBody(move(body));
}
```

### 6.6.3 目录列表生成

访问一个目录时，生成 HTML 文件列表：

```cpp
void serveDirectory(const string& dirPath, const string& urlPath, HttpResponse* resp) {
    DIR* dir = opendir(dirPath.c_str());

    // 读取目录条目并排序
    vector<string> names;
    struct dirent* entry;
    while ((entry = readdir(dir)) != nullptr)
        names.push_back(entry->d_name);
    sort(names.begin(), names.end());
    closedir(dir);

    // 生成 HTML
    ostringstream html;
    html << "<html><head><meta charset='utf-8'><title>目录列表</title></head><body>";
    html << "<h2>目录：" << urlPath << "</h2><ul>";

    for (auto& name : names) {
        string encoded = UrlCodec::encode(name);  // 中文文件名编码
        string href    = urlPath + "/" + encoded;
        html << "<li><a href='" << href << "'>" << name << "</a></li>";
    }
    html << "</ul></body></html>";

    resp->setStatusCode(k200Ok);
    resp->setContentType("text/html; charset=utf-8");
    resp->setBody(html.str());
}
```

**效果：**
```
目录：/photos/
• ../
• 北京旅游.jpg
• 2024-01-01.mp4
• README.txt
```

---

## 6.7 Keep-Alive 处理

```cpp
void HttpServer::handleRequest(const TcpConnectionPtr& conn, const HttpRequest& req) {
    bool keepAlive = req.keepAlive();
    HttpResponse resp(keepAlive);

    serveStaticFile(conn, req, &resp);  // 填充响应

    Buffer out;
    resp.appendToBuffer(&out);
    conn->send(out.retrieveAllAsString());

    if (!keepAlive)
        conn->shutdown();  // 非 keep-alive：发完就关
    // 若是 keep-alive：保持连接，等下一个请求（时间轮会超时踢出）
}
```

---

> **下一章**：[第7章 时间轮](07_时间轮.md) — O(1) 定时器，自动踢除不活跃连接
