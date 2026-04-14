#pragma once
#include <functional>
#include <vector>
#include <memory>
#include <atomic>
#include <sys/types.h>
#include "../base/Mutex.h"

class Channel;
class Poller;

// Reactor 核心：一个线程对应一个 EventLoop
class EventLoop {
public:
    using Functor = std::function<void()>;

    EventLoop();
    ~EventLoop();

    void loop();
    void quit();

    // 在本 loop 的线程中执行 cb
    void runInLoop(Functor cb);
    // 将 cb 加入队列，等待 loop 执行
    void queueInLoop(Functor cb);

    void updateChannel(Channel* channel);
    void removeChannel(Channel* channel);

    bool isInLoopThread() const;
    void assertInLoopThread() const;

    // 唤醒 epoll_wait（跨线程通知）
    void wakeup();

private:
    void handleRead();          // 读 eventfd，消费 wakeup
    void doPendingFunctors();

    using ChannelList = std::vector<Channel*>;

    std::atomic<bool>          running_;
    pid_t                      threadId_;

    std::unique_ptr<Poller>    poller_;

    int                        wakeupFd_;
    std::unique_ptr<Channel>   wakeupChannel_;

    ChannelList                activeChannels_;

    MutexLock                  mutex_;
    std::vector<Functor>       pendingFunctors_;
    bool                       callingPendingFunctors_;
};
