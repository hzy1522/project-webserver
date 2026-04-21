#pragma once                             // 头文件卫士，防止重复包含
#include <functional>                     // std::function 用于存储回调函数
#include <vector>                         // 动态数组，存储活跃 Channel
#include <memory>                         // std::unique_ptr 智能指针
#include <atomic>                         // 原子类型，用于线程安全的 running_ 标志
#include <sys/types.h>                    // pid_t 类型定义
#include "../base/Mutex.h"                // 自定义互斥锁，保护 pendingFunctors_

class Channel;    // 前向声明，只用到指针，不需要包含头文件
class Poller;     // 前向声明，只用到指针

// Reactor 核心：一个线程对应一个 EventLoop
// 每个 IO 线程跑一个 EventLoop 主循环，负责处理所有 IO 事件和任务回调
class EventLoop {
public:
    using Functor = std::function<void()>; // 可调用对象类型，用于任务回调

    EventLoop();    // 构造函数：创建 eventfd，初始化 wakeupChannel
    ~EventLoop();   // 析构函数：关闭 eventfd，清理资源

    void loop();    // 启动主循环，阻塞在这里直到 quit()
    void quit();    // 退出主循环

    // 在本 loop 的线程中执行 cb
    // 如果调用者就在当前线程，直接执行；否则丢到 queueInLoop
    void runInLoop(Functor cb);
    // 将 cb 加入队列，等待 loop 执行（跨线程投递任务用）
    void queueInLoop(Functor cb);

    // 更新 Channel 到 epoll（增加/修改监听事件）
    void updateChannel(Channel* channel);
    // 从 epoll 中移除 Channel
    void removeChannel(Channel* channel);

    // 检查当前调用线程是否就是 EventLoop 所在线程
    bool isInLoopThread() const;
    // 断言必须在 EventLoop 线程调用，否则崩掉（调试用）
    void assertInLoopThread() const;

    // 唤醒 epoll_wait（跨线程通知）
    // 通过往 eventfd 写数据，让阻塞的 epoll_wait 返回
    void wakeup();

private:
    void handleRead();          // 读 eventfd，消费 wakeup 信号，清空 eventfd
    void doPendingFunctors();   // 执行所有投递来的 pending 任务

    using ChannelList = std::vector<Channel*>; // 活跃 Channel 列表类型

    std::atomic<bool>          running_;         // 循环是否在运行，原子变量支持多线程读写
    pid_t                      threadId_;        // EventLoop 所在线程的 TID，用来判断是否在正确线程

    std::unique_ptr<Poller>    poller_;         // epoll 封装器，负责调用 epoll_wait

    int                        wakeupFd_;       // eventfd 文件描述符，用于跨线程唤醒
    std::unique_ptr<Channel>   wakeupChannel_; // wakeupFd 对应的 Channel，注册到 epoll

    ChannelList                activeChannels_; // epoll_wait 返回的活跃 Channel 列表

    MutexLock                  mutex_;          // 互斥锁，保护 pendingFunctors_ 并发访问
    std::vector<Functor>       pendingFunctors_; // 待执行的任务队列，跨线程投递过来的任务放这里
    bool                       callingPendingFunctors_; // 标记是否正在执行 pendingFunctors，用于判断是否需要 wakeup
};
