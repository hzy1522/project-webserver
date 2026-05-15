# 第3章 Reactor 模型

> 这是整个项目最重要的一章。理解了 Reactor，就理解了 Nginx、Redis、Node.js 的核心架构。

---

## 3.1 餐厅类比

用餐厅来类比三种服务模型：

### 模型1：多进程（传统 Apache）
```
来一个客人，fork 一个子进程专门服务他。
优点：简单
缺点：10000 个客人 = 10000 个进程，内存耗尽
```

### 模型2：多线程（传统多线程服务器）
```
线程池有 N 个服务员线程。来一个请求，分配一个线程。
优点：比进程轻量
缺点：线程切换开销大；阻塞IO时线程被占用；上限仍然有限
```

### 模型3：Reactor（本项目的方式）
```
1 个服务员 + 叫号系统（epoll）
- 所有客人拿号坐下等
- 叫号系统监控所有客人的状态
- 哪个客人的菜好了（IO就绪），才去服务他
- 服务完立刻去服务下一个
```

---

## 3.2 Reactor 模式的核心思想

Reactor 模式的核心：**"不要阻塞，用事件驱动"**

```
┌─────────────────────────────────┐
│           EventLoop             │
│                                 │
│  while (running) {              │
│      events = epoll_wait();     │  ← 等待事件（唯一的阻塞点）
│      for event in events:       │
│          event.handle();        │  ← 处理事件（必须快速，不能阻塞）
│      do_pending_tasks();        │  ← 执行跨线程提交的任务
│  }                              │
└─────────────────────────────────┘
```

**关键规则：**
1. EventLoop 中的处理函数必须快速完成，**绝对不能阻塞**
2. 如果需要做耗时操作（读大文件、数据库查询），交给工作线程池
3. 所有 IO 操作都是**非阻塞**的

---

## 3.3 单 Reactor 模式（基础版）

```
┌──────────────────────────────────────┐
│              单线程                   │
│                                      │
│  epoll_wait ──► accept 新连接        │
│             ──► 读取请求数据         │
│             ──► 解析 HTTP            │
│             ──► 读文件               │
│             ──► 发送响应             │
└──────────────────────────────────────┘
```

**问题**：所有事情一个线程做，读大文件时会卡住所有连接。

---

## 3.4 主从 Reactor 模式（本项目采用）

```
┌──────────────────────────────────────────────────────┐
│                   主 Reactor（主线程）                 │
│                                                      │
│  epoll_wait ──► 只做 accept（接受新连接）             │
│             └──► 把 connfd 分发给子 Reactor           │
└──────────────────────────┬───────────────────────────┘
                           │ 轮询分发 connfd
          ┌────────────────┼───────────────────┐
          ▼                ▼                   ▼
┌──────────────┐  ┌──────────────┐   ┌──────────────┐
│ 子Reactor 1  │  │ 子Reactor 2  │   │ 子Reactor N  │
│ （线程1）    │  │ （线程2）    │   │ （线程N）    │
│              │  │              │   │              │
│ epoll_wait   │  │ epoll_wait   │   │ epoll_wait   │
│ 读请求       │  │ 读请求       │   │ 读请求       │
│ 解析HTTP     │  │ 解析HTTP     │   │ 解析HTTP     │
│ 发送响应     │  │ 发送响应     │   │ 发送响应     │
└──────────────┘  └──────────────┘   └──────────────┘
```

**优点：**
- 主线程专注于 accept，不会因为数据处理而慢
- 子线程并行处理 IO，充分利用多核 CPU
- 每个子 Reactor 单线程操作，无需锁（同一连接的读写在同一线程）

---

## 3.5 代码对应关系

### EventLoop：Reactor 的核心

```cpp
// src/net/EventLoop.cpp

void EventLoop::loop() {
    running_ = true;

    while (running_) {
        activeChannels_.clear();

        // ① 等待 IO 事件（唯一阻塞点）
        poller_->poll(10000, activeChannels_);

        // ② 处理所有就绪的 fd
        for (Channel* ch : activeChannels_)
            ch->handleEvent();   // 调用对应的回调（读/写/关闭）

        // ③ 执行跨线程提交的任务
        doPendingFunctors();
    }
}
```

### Channel：fd 的事件管理员

```cpp
// src/net/Channel.h

class Channel {
    int fd_;          // 被监视的文件描述符
    int events_;      // 关注的事件（EPOLLIN / EPOLLOUT）
    int revents_;     // epoll 返回的实际发生事件

    // 事件发生时调用的回调函数
    EventCallback readCallback_;   // 可读时
    EventCallback writeCallback_;  // 可写时
    EventCallback closeCallback_;  // 关闭时
};
```

每一个 fd（socket）对应一个 Channel，Channel 知道：
- 这个 fd 关注什么事件？（注册到 epoll 中）
- 事件发生时调用哪个函数？

### Poller：epoll 的封装

```cpp
// src/net/Poller.cpp

void Poller::poll(int timeoutMs, ChannelList& activeChannels) {
    // 调用 epoll_wait，等待事件
    int numEvents = epoll_wait(epollfd_,
                               events_.data(),
                               events_.size(),
                               timeoutMs);

    // 把就绪的 Channel 填入 activeChannels
    for (int i = 0; i < numEvents; i++) {
        Channel* ch = (Channel*)events_[i].data.ptr;
        ch->setRevents(events_[i].events);
        activeChannels.push_back(ch);
    }
}
```

---

## 3.6 跨线程通信：如何安全地操作另一个 EventLoop？

子 Reactor 运行在各自的线程中。当主线程 accept 到新连接后，需要把新连接的 fd 交给某个子 Reactor 处理。

**问题：** 直接操作另一个线程的数据结构会有竞态条件！

**解决方案：** `runInLoop` + `eventfd` 唤醒机制

```
主线程                           子线程 1（EventLoop）
  │                                  │
  │  newConnection(connfd)           │  阻塞在 epoll_wait...
  │                                  │
  │  subLoop->queueInLoop(task)      │
  │  ─── 把 task 放入队列 ──────────►│
  │  ─── 写 eventfd（唤醒）─────────►│ epoll_wait 返回
  │                                  │
  │                                  │  handleRead(eventfd)  // 消费唤醒
  │                                  │  doPendingFunctors()  // 执行任务
  │                                  │    → conn->connectEstablished()
```

**代码实现：**

```cpp
// EventLoop.cpp

void EventLoop::queueInLoop(Functor cb) {
    {
        MutexLockGuard lock(mutex_);
        pendingFunctors_.push_back(std::move(cb));  // 放入任务队列
    }
    wakeup();  // 写 eventfd，唤醒 epoll_wait
}

void EventLoop::wakeup() {
    uint64_t one = 1;
    write(wakeupFd_, &one, sizeof(one));  // eventfd 写入，触发可读事件
}

void EventLoop::doPendingFunctors() {
    std::vector<Functor> functors;
    {
        MutexLockGuard lock(mutex_);
        functors.swap(pendingFunctors_);  // 快速交换，减少持锁时间
    }
    for (auto& f : functors) f();  // 在本线程执行所有挂起任务
}
```

---

## 3.7 一图理解整个流程

```
主线程 (Main Reactor)
┌─────────────────────────────────────────────────────────────┐
│  EventLoop::loop()                                          │
│     │                                                       │
│     ▼                                                       │
│  epoll_wait() ◄──── listenfd (监听新连接)                   │
│     │                                                       │
│     ▼ (有新连接来了)                                         │
│  Acceptor::handleRead()                                     │
│     │  accept() → 得到 connfd                              │
│     │                                                       │
│     ▼                                                       │
│  TcpServer::newConnection(connfd)                           │
│     │  选择子Reactor（轮询）                                 │
│     │  创建 TcpConnection 对象                              │
│     │                                                       │
│     └──► subLoop->queueInLoop(conn->connectEstablished)    │
│                    ↓（写 eventfd 唤醒子线程）               │
└─────────────────────────────────────────────────────────────┘

子线程 (Sub Reactor)
┌─────────────────────────────────────────────────────────────┐
│  EventLoop::loop()                                          │
│     │                                                       │
│     ▼                                                       │
│  epoll_wait() ◄──── 被 eventfd 唤醒 + connfd 的读写事件    │
│     │                                                       │
│     ├──► doPendingFunctors()                                │
│     │      → conn->connectEstablished()                    │
│     │         把 connfd 注册到本线程的 epoll                │
│     │                                                       │
│     └──► Channel::handleEvent()  (之后有数据来时)           │
│              → TcpConnection::handleRead()                  │
│                 → 读数据到 Buffer                           │
│                 → 调用 messageCallback                      │
│                    → HttpServer::onMessage()                │
│                       → 状态机解析 HTTP                     │
│                       → 构造响应                           │
│                       → conn->send(response)               │
└─────────────────────────────────────────────────────────────┘
```

---

## 3.8 为什么"一线程一 EventLoop"？

这是 **One Loop Per Thread** 原则：

```
线程1 ── EventLoop1（管连接1、连接2、连接3...）
线程2 ── EventLoop2（管连接4、连接5、连接6...）
线程3 ── EventLoop3（管连接7、连接8、连接9...）
```

**好处：**
- 同一连接的所有操作（读、写、关闭）都在同一线程，**完全无锁**
- 不同连接由不同线程并行处理
- 充分利用多核 CPU

---

> **下一章**：[第4章 基础层](04_基础层.md) — 互斥锁、内存池、线程池的实现
