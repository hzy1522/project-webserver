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

| 组件 | 技术 |
|------|------|
| IO 多路复用 | epoll (ET 模式) |
| 并发模型 | 主从 Reactor |
| 数据库 | MySQL |
| 缓存 | Redis |
| 构建系统 | CMake |
| 语言 | C++17 |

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

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/ping` | 健康检查 |
| GET | `/api/stats` | 服务器状态 |
| GET | `/api/users` | 获取所有用户 |
| GET | `/api/users/:id` | 获取单个用户（带缓存） |
| POST | `/api/users` | 创建用户 |
| DELETE | `/api/users/:id` | 删除用户（清除缓存） |
| GET | `/api/cache/:key` | 获取缓存值 |
| POST | `/api/cache/:key?ttl=60` | 设置缓存（带 TTL） |
| DELETE | `/api/cache/:key` | 删除缓存 |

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
