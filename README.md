# WebServer

基于 C++17 实现的高性能 HTTP Web 服务器，采用 Reactor 模型，支持 MySQL/Redis 连接池和 HTTP 路由。

## 特性

- **Reactor 模型** - 主从 Reactor 架构，epoll ET 模式，支持高并发
- **连接池** - 线程安全的 MySQL 和 Redis 连接池
- **HTTP 路由** - 支持路径参数的动态路由（如 `/api/users/:id`）
- **旁路缓存模式** - Redis 缓存，未命中自动回源 MySQL
- **静态文件服务** - sendfile 零拷贝高效发送文件
- **时间轮** - O(1) 复杂度管理不活跃连接超时
- **URL 编解码** - 支持中文路径

## 架构图

```
浏览器 / curl / Postman
         │
         ▼
┌─────────────────────────────────────┐
│         主 Reactor（主线程）          │
│   epoll_wait → Acceptor → 新连接     │
└──────────────┬──────────────────────┘
               ▼
    ┌──────────────────────┐
    │  子 Reactor（工作线程）│
    │   读请求 → 解析 HTTP   │
    └──────────┬───────────┘
               ▼
┌─────────────────────────────────────┐
│   HttpServer + Router               │
│   GET /api/users/:id                │
│        ├── Redis 缓存查询             │
│        │    ├── 命中 → 直接返回       │
│        │    └── 未命中 → MySQL → 缓存 │
│        └── 响应发回浏览器              │
└─────────────────────────────────────┘
         │                │
         ▼                ▼
┌──────────────┐  ┌──────────────┐
│ MySQL 连接池  │  │ Redis 连接池  │
│  (10 连接)    │  │  (8 连接)    │
└──────────────┘  └──────────────┘
```

## 技术栈


| 组件      | 技术            |
| ------- | ------------- |
| IO 多路复用 | epoll (ET 模式) |
| 并发模型    | 主从 Reactor    |
| 数据库     | MySQL         |
| 缓存      | Redis         |
| 构建系统    | CMake         |
| 语言      | C++17         |


## 快速开始

### 环境要求

- Linux（推荐 Ubuntu/Debian）
- CMake 3.10+
- MySQL
- Redis
- libmysqlclient-dev, libhiredis-dev

### 编译

```bash
# 安装依赖 (Ubuntu/Debian)
sudo apt install -y build-essential cmake \
    libmysqlclient-dev libhiredis-dev \
    mysql-server redis-server

# 编译
chmod +x build.sh && ./build.sh
```

### 初始化数据库

```bash
mysql -u root -p < sql/init.sql
```

### 运行

```bash
./build/webserver -p 8080 -t 4 --mysql-pass '你的密码' --mysql-db webserver
```

### 测试

```bash
# 健康检查
curl http://localhost:8080/api/ping

# 查看连接池状态
curl http://localhost:8080/api/stats

# 创建用户（中文请用 --data-urlencode 自动编码，或者手动 URL 编码）
curl -X POST http://localhost:8080/api/users \
  --data-urlencode "name=张三" \
  --data-urlencode "email=zhangsan@example.com"

# 查询所有用户
curl http://localhost:8080/api/users

# 查询单个用户（观察 X-Cache 响应头，第一次 MISS，第二次 HIT）
curl -i http://localhost:8080/api/users/1
curl -i http://localhost:8080/api/users/1

# 删除用户（会同时清除 Redis 缓存）
curl -X DELETE http://localhost:8080/api/users/1

# Redis 缓存操作
curl http://localhost:8080/api/cache/user:1
curl -X POST "http://localhost:8080/api/cache/mykey?ttl=60" -d "hello world"
curl -X DELETE http://localhost:8080/api/cache/mykey
```

#### 跟着请求走流程（学习必备）

启动服务器后，你会在终端看到完整的请求处理流程日志：
```
[1] EventLoop::loop() 线程 1234 有 1 个活跃事件
[2] Acceptor::handleRead() 收到新连接，socket fd = 5
[3] TcpConnection::handleRead() 读到 97 字节数据
[4] HttpContext::parseRequest() 开始解析请求行
[5] HttpServer::handleRequest() GET /api/ping
[6] Router::dispatch() 匹配到路由: /api/ping
[7] 执行业务 handler: /api/ping
[8] TcpConnection::handleWrite() 发送了 123 字节响应
```

**建议学习顺序：**
1. 先跑通整个流程，观察上面 8 步日志
2. 再逐个看每个步骤对应的源码，断点调试
3. 最后画一张完整的架构图

## API 接口


| 方法     | 路径                       | 说明          |
| ------ | ------------------------ | ----------- |
| GET    | `/api/ping`              | 健康检查        |
| GET    | `/api/stats`             | 服务器状态       |
| GET    | `/api/users`             | 获取所有用户      |
| GET    | `/api/users/:id`         | 获取单个用户（带缓存） |
| POST   | `/api/users`             | 创建用户        |
| DELETE | `/api/users/:id`         | 删除用户（清除缓存）  |
| GET    | `/api/cache/:key`        | 获取缓存值       |
| POST   | `/api/cache/:key?ttl=60` | 设置缓存（带 TTL） |
| DELETE | `/api/cache/:key`        | 删除缓存        |


## Docker 部署

```bash
# 构建镜像
docker build -t webserver .

# 运行容器
docker run -it --rm -p 8080:8080 -v $(pwd):/app webserver bash

# 容器内执行
service mysql start
redis-server --daemonize yes
mkdir -p build && cd build && cmake .. && make -j4
./webserver -p 8080 -t 4 --mysql-host 127.0.0.1 --mysql-user root --mysql-pass '' --mysql-db webserver
```

## 项目结构

```
src/
├── main.cpp              # 入口文件
├── base/                 # 基础工具层（Mutex、MemoryPool、ThreadPool）
├── net/                  # 网络层（Poller、EventLoop、TcpConnection）
├── http/                 # HTTP 层（Router、HttpContext、HttpServer）
├── db/                   # 数据库层（MySQLPool、RedisPool）
└── timer/                # 定时器（TimeWheel）
```

## 速成学习指南

项目本身在 `docs/` 目录提供了完整的学习文档，以下是快速上手路线：

### 标准学习路径

**第一步：先读文档（建立概念）**，按顺序阅读：

| 章节 | 文件 | 内容 |
|------|------|------|
| 1 | [01_项目全景.md](docs/01_项目全景.md) | 全局架构、技术栈 |
| 2 | [02_网络基础.md](docs/02_网络基础.md) | TCP/IP、Socket、HTTP 基础 |
| 3 | [03_Reactor模型.md](docs/03_Reactor模型.md) | 理解核心设计模式 |
| 4 | [04_基础层.md](docs/04_基础层.md) | 互斥锁、内存池、线程池 |
| 5 | [05_网络层.md](docs/05_网络层.md) | EventLoop、Channel、TcpConnection |
| 6 | [06_HTTP层.md](docs/06_HTTP层.md) | HTTP 解析、路由、静态文件 |
| 7 | [07_时间轮.md](docs/07_时间轮.md) | 超时连接管理 |
| 8 | [08_数据库层.md](docs/08_数据库层.md) | 连接池实现、缓存模式 |
| 9 | [09_完整请求流程.md](docs/09_完整请求流程.md) | 串联整个请求生命周期 |
| 10 | [10_代码学习路线.md](docs/10_代码学习路线.md) | 代码阅读顺序指南 |

**第二步：再读代码（按五遍法由浅入深）**：

| 遍数 | 聚焦 | 文件 |
|------|------|------|
| 第一遍 | 理解骨架 | main.cpp → EventLoop → Channel → Poller |
| 第二遍 | 连接管理 | Socket → Acceptor → TcpConnection → TcpServer |
| 第三遍 | HTTP 处理 | Buffer → HttpContext → Router → HttpServer |
| 第四遍 | 数据库层 | MySQLPool → RedisPool |
| 第五遍 | 基础工具 | Mutex → MemoryPool → TimeWheel |

### 2天速成计划（高强度聚焦核心）

如果你只有 2 天时间，按这个计划走：

**第一天：搞定 Reactor 核心架构（约 8 小时）**

| 时间 | 内容 | 目标 |  回答  |
|------|------|------|------|
| 0:00-0:45 | 读 docs/01_项目全景.md + README.md | 记住整体架构图、主从 Reactor 分工、技术栈 | |
| 0:45-1:30 | 读 docs/02_网络基础.md | 回忆 Socket、字节序、HTTP 协议基础知识 | |
| 1:30-3:00 | 读 docs/03_Reactor模型.md + 代码<br>`EventLoop.h` → `EventLoop.cpp`<br>`Poller.h` → `Poller.cpp`<br>`Channel.h` → `Channel.cpp` | **必须理解**：<br>• Reactor 核心思想是什么<br>• 什么是 ET 边缘触发<br>• EventLoop 的 `loop()` 做了什么循环<br>• channel 是什么，它和 fd 的关系<br>• 为什么需要 `wakeupFd_` |<br>• reactor核心思想是：事件驱动，io多路复用。 <br>• ET边缘触发：只有状态变化时才通知一次（从无数据→有数据）类似：水杯从空变满时提醒你一次，之后不再提醒。<br>• EventLoop 的 `loop()`阻塞等待epolll事件，遍历所有channel，让channel处理它自己的事件。处理完io，执行所有吸跨线程投递来的任务。<br>• channel是文件描述符(fd) + 它关注的事件 + 事件发生时的回调函数。因为为了让别的线程能把阻塞在 epoll_wait 的 EventLoop 唤醒，立刻执行刚投递过来的任务。|

> **关键点**：主 Reactor 只负责 accept，把连接分发到子 Reactor（工作线程），子 Reactor 负责读写

| 时间 | 内容 | 目标 | 回答 |
|------|------|------|------|
| 0:00-1:00 | docs/05_网络层.md + 代码<br>`Socket.h` → `Socket.cpp`<br>`Acceptor.h` → `Acceptor.cpp`<br>`Buffer.h` → `Buffer.cpp` | 理解：<br>• 为什么 socket 要设为非阻塞<br>• accept 在 ET 模式下为什么要循环到 EAGAIN | <br>•不让某一个 socket 的 IO 卡住整个 EventLoop 线程，让所有连接公平共享这个线程，同时满足 epoll ET（边缘触发）的工作要求。<br>•ET（边缘触发）只通知一次，同一时间可能有多个连接到达，必须循环 accept 完所有连接，直到 EAGAIN，不然剩下的连接就永远不会被处理了。|
| 1:00-3:00 | `TcpConnection.h` → `TcpConnection.cpp`<br>`TcpServer.h` → `TcpServer.cpp` | **必须理解**：<br>• 新连接建立后，TcpServer 怎么分发到 IO 线程<br>• 数据到来时，读是怎么进行的<br>• 发送数据为什么需要缓冲区（应用层写缓存） | |
| 3:00-4:00 | docs/04_基础层.md 重点只看锁部分<br>`base/Mutex.h` | 理解：SpinLock vs MutexLock，RAII 加锁 | |
| 4:00-5:00 | docs/07_时间轮.md + `TimeWheel.h` | 只需要理解：为什么不用定时器堆，要用时间轮？时间轮 O(1) 原理 | |

**第二天：搞定 HTTP + 数据库（约 8 小时）**

| 时间 | 内容 | 目标 |
|------|------|------|
| 0:00-1:30 | docs/06_HTTP层.md + 代码<br>`HttpRequest.h`<br>`HttpContext.h` → `HttpContext.cpp` | **必须理解**：<br>• 为什么用状态机解析 HTTP？<br>• 怎么判断一个请求解析完整了 |
| 1:30-3:00 | `Router.h` → `Router.cpp`<br>`HttpResponse.h` → `HttpResponse.cpp`<br>`Codec.h` | 理解：<br>• 动态路由 `/:id` 匹配原理<br>• URL 编解码为什么需要（中文路径问题） |
| 3:00-4:00 | `HttpServer.h` → `HttpServer.cpp` | 串联起来理解：新连接 → 消息到达 → 解析请求 → 路由分发 → 发送响应 |

| 时间 | 内容 | 目标 |
|------|------|------|
| 0:00-2:00 | docs/08_数据库层.md + 代码<br>`MySQLPool.h` → `MySQLPool.cpp`<br>`RedisPool.h` → `RedisPool.cpp` | **必须理解**：<br>• 连接池解决什么问题（为什么每次新建连接不行）<br>• 旁路缓存（Cache-Aside）模式工作流程<br>• RAII 怎么保证连接自动归还 |
| 2:00-2:45 | docs/09_完整请求流程.md + `src/main.cpp` | 全局串联：一个请求 `GET /api/users/1` 从内核 → 用户程序 → MySQL → Redis → 客户端完整走过哪些函数 |
| 2:45-4:00 | 编译运行起来测试<br>• `./build.sh`<br>• 初始化数据库<br>• 启动服务<br>• curl 测试各个接口<br>• 观察两次请求 `GET /api/users/1` 的 `X-Cache` HIT/MISS | 验证你的理解，看缓存是否真的工作 |

### 需要跳过的内容（时间不够时）

- `base/MemoryPool.h` - 内存池优化，不影响理解核心架构
- `base/ThreadPool.h` - 这个项目其实没用线程池，用的是 one loop per thread
- 细节：HTTP 只实现了 GET/POST/DELETE，没实现全量 HTTP，不重要

### 学习时间预估

| 目标 | 时间 |
|------|------|
| 理解整体架构 | 1-2 小时（只看文档） |
| 通读所有代码 | 一个周末（每天 4-6 小时） |
| 深入理解每个组件 | 一周左右（每天 1-2 小时） |

---

**2天后你能掌握**：
✅ 能说清楚主从 Reactor 每个线程负责什么  
✅ 能讲清楚 epoll ET 模式使用注意事项  
✅ 能画出一次完整 HTTP 请求的调用链  
✅ 能解释连接池的设计思路和为什么需要它  
✅ 能讲清楚旁路缓存模式的工作流程  
✅ 面试能说清这个项目的难点和亮点

---

## 🎯 面试高频问题汇总（背下来直接用）

### Reactor 模型
1. **什么是 Reactor 模式？**
   > Reactor 是一种事件驱动的 IO 处理模式。核心思想：主线程（主 Reactor）只负责监听和 accept 新连接，把连接分发给子 Reactor（IO 线程）。每个子 Reactor 跑一个 EventLoop 循环，阻塞在 epoll_wait 上，监听连接的读写事件。有事件就调用对应的回调函数处理。

2. **主从 Reactor 分工？**
   > 主 Reactor：只负责 accept 新连接，一个线程足够（因为 accept 非常快）
   > 从 Reactor：每个 IO 线程一个，负责连接的读写和解码，业务 handler。

3. **为什么需要 wakeupFd？跨线程唤醒原理？**
   > EventLoop 阻塞在 epoll_wait 时，其他线程要给它投递任务，必须先唤醒。
   > 方法：创建一个 eventfd，注册到 epoll。需要唤醒时往 eventfd 写 8 字节，
   > epoll_wait 检测到可读立刻返回。比 pipe 轻量，只需要一个文件描述符。

4. **epoll ET vs LT？为什么用 ET？**
   > LT（水平触发）：只要缓冲区有数据，就一直通知。优点是编程简单，不容易丢数据。
   > ET（边缘触发）：只有状态变化时才通知一次。优点是性能更高，减少 epoll_wait 调用次数。
   > 缺点：必须用非阻塞 socket，而且必须循环读写到 EAGAIN，不然数据会丢。

---

### 连接池
5. **为什么需要连接池？每次新建连接不行吗？**
   > 不行，三个原因：
   > 1. TCP 三次握手 + MySQL 认证 = 3-4 RTT，每次新建延迟太高
   > 2. MySQL 最大连接数有限，高并发下会被打满
   > 3. 频繁建连/拆连会产生大量 TIME_WAIT 状态，浪费系统资源
   > 
   > 连接池：提前建立好 N 个长连接，需要时取，用完归还，复用连接。

6. **连接池怎么保证线程安全？**
   > 1. 互斥锁保护连接队列的 push/pop
   > 2. 条件变量 wait 等待空闲连接
   > 3. notify_one 唤醒一个等待线程（避免惊群效应）
   > 4. RAII guard 类，出作用域自动归还连接，防止异常时泄露

---

### 缓存模式
7. **旁路缓存（Cache-Aside）模式流程？**
   > 读：先查 Redis → 命中直接返回 → 未命中查 MySQL → 结果写回 Redis
   > 写：先更新 MySQL → 再删除 Redis 缓存（注意是删除，不是更新）
   > 
   > 为什么删除而不是更新？并发场景下更新缓存会有数据不一致问题，删除是幂等的，下次读自然回源。

8. **缓存击穿、穿透、雪崩的区别和解决方案？**
   > | 问题 | 现象 | 解决方案 |
   > |------|------|----------|
   > | 缓存击穿 | 热点 key 失效，大量请求打到 MySQL | 互斥锁、永不过期、预热 |
   > | 缓存穿透 | 查询不存在的数据，每次都打 MySQL | 布隆过滤器、缓存空值（短 TTL） |
   > | 缓存雪崩 | 大量 key 同时过期，MySQL 压力骤增 | 过期时间加随机值、多级缓存、熔断降级 |

---

### 时间轮
9. **为什么用时间轮不用定时器堆？时间轮 O(1) 原理？**
   > 定时器堆：插入 O(logN)，删除 O(logN)，适用于定时器少的场景
   > 时间轮：环形数组，每个槽对应一个时间单位。插入时只需要计算偏移量，O(1)。
   > 超时检查只需要扫当前槽，批量超时，适合大量连接的超时管理。
   > 
   > 原理：每个连接续期时，把定时器重新插到尾部，类似钟表的指针走动。

---

### 项目亮点
10. **这个项目有什么亮点/难点？**
    > 架构方面：主从 Reactor 多线程模型，one loop per thread 经典设计
    > 性能方面：epoll ET 模式、sendfile 零拷贝、时间轮 O(1) 超时管理
    > 工程方面：线程安全连接池、旁路缓存模式、RAII 资源管理
    > 细节方面：eventfd 跨线程唤醒、URL 编解码、SQL 注入防护、TIME_WAIT 优化