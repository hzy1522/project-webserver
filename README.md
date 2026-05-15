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
curl http://localhost:8080/api/ping
curl http://localhost:8080/api/users
curl http://localhost:8080/api/users/1   # 第一次请求（缓存未命中）
curl http://localhost:8080/api/users/1   # 第二次请求（缓存命中）
```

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