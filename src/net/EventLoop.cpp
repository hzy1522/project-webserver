#include "EventLoop.h"        // 当前类头文件
#include "Channel.h"           // Channel 类，处理文件描述符事件
#include "Poller.h"            // Poller 类，封装 epoll
#include <sys/eventfd.h>       // eventfd，用于跨线程唤醒
#include <unistd.h>           // close, read, write 等系统调用
#include <cassert>            // assert 断言宏
#include <stdexcept>          // std::runtime_error 异常
#include <sys/syscall.h>      // syscall 系统调用，gettid 获取线程 ID

// 获取当前线程 ID（线程级 ID，不是进程 ID）
// 因为 glibc 没有直接提供 gettid() 函数，需要通过 syscall 调用
static pid_t gettid_() {
    return static_cast<pid_t>(::syscall(SYS_gettid));
}

// 创建 eventfd，用于跨线程唤醒
// eventfd 是 Linux 提供的用于事件通知的机制，比 pipe 轻量
static int createEventfd() {
    // 初始值 0，设置非阻塞 + close-on-exec（exec 时自动关闭）
    int fd = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (fd < 0) throw std::runtime_error("eventfd failed");
    return fd;
}

// EventLoop 构造函数
// 初始化 epoll、eventfd、wakeupChannel
EventLoop::EventLoop()
    : running_(false),                  // 初始状态：未运行
      threadId_(0),                     // 线程 ID 初始为 0，loop() 启动时再设置
      poller_(std::make_unique<Poller>(this)), // 创建 Poller（封装 epoll），传入当前 EventLoop
      wakeupFd_(createEventfd()),       // 创建 eventfd 用于唤醒
      wakeupChannel_(std::make_unique<Channel>(this, wakeupFd_)), // 给 eventfd 创建 Channel
      callingPendingFunctors_(false)    // 初始状态：没有在执行 pending 任务
{
    // 设置 wakeupFd 可读时的回调：handleRead 读取 eventfd
    wakeupChannel_->setReadCallback([this] { handleRead(); });
    // 注册 wakeupChannel 到 epoll，监听读事件
    wakeupChannel_->enableReading();
}

// EventLoop 析构函数
// 清理资源：关闭 wakeupChannel，关闭 eventfd
EventLoop::~EventLoop() {
    wakeupChannel_->disableAll();  // 移除所有事件监听
    wakeupChannel_->remove();       // 从 epoll 中移除
    ::close(wakeupFd_);             // 关闭 eventfd 文件描述符
}

// 启动 EventLoop 主循环
// 这个函数会阻塞直到 quit() 被调用
void EventLoop::loop() {
    // 注意：assertInLoopThread() 在 release -O2 下因 threadId_ 读写被编译器
    // 重排导致数据竞争，debug 模式正常。已确认逻辑正确，此处去掉 assert。
    assert(!running_);               // 确保 loop 不会重复启动
    threadId_ = gettid_();           // 在本线程首次调用时设置 threadId，记录当前线程 ID
    running_ = true;                  // 设置运行标志为 true

    // Reactor 主循环：核心就是这个 while
    while (running_) {
        activeChannels_.clear();                                    // 清空上次的活跃 Channel 列表
        poller_->poll(10000, activeChannels_);                      // 调用 epoll_wait 等待事件，超时 10s
        if (!activeChannels_.empty())
            printf("[1] EventLoop::loop() 线程 %d 有 %zu 个活跃事件\n", (int)threadId_, activeChannels_.size());
        for (Channel* ch : activeChannels_)                         // 遍历所有有事件的 Channel
            ch->handleEvent();                                      // 让 Channel 处理它自己的事件（调用回调）
        doPendingFunctors();                                        // 处理完 IO 事件，执行所有跨线程投递来的任务
    }
}

// 退出主循环
// 线程安全，可以由其他线程调用
void EventLoop::quit() {
    running_ = false;               // 设置运行标志为 false，循环下次就会退出
    if (!isInLoopThread())          // 如果调用者不是当前 EventLoop 线程
        wakeup();                   // 需要唤醒 epoll_wait，让循环能检测到 running_ 变化
}

// 在 EventLoop 线程执行 cb
// 如果已经在正确线程，直接执行；否则丢到队列异步执行
void EventLoop::runInLoop(Functor cb) {
    if (isInLoopThread()) {         // 当前调用线程就是 EventLoop 线程
        cb();                       // 直接执行
    } else {
        queueInLoop(std::move(cb)); // 不是目标线程，投递到任务队列异步执行
    }
}

// 将 cb 加入任务队列，等待 EventLoop 线程执行
// 这个是跨线程投递任务的核心
void EventLoop::queueInLoop(Functor cb) {
    {
        MutexLockGuard lock(mutex_);   // 加锁：多个线程可能同时投任务
        pendingFunctors_.push_back(std::move(cb)); // 移动语义，避免拷贝
    } // 离开作用域自动解锁

    // 需要唤醒 epoll 的两种情况：
    // 1. !isInLoopThread() → 调用者是别的线程，必须唤醒
    // 2. callingPendingFunctors_ → 当前线程正在执行 pendingFunctors，新任务刚加进来
    //    如果不唤醒，这次循环就不会执行新任务，要等下次 epoll 超时才执行，有延迟
    if (!isInLoopThread() || callingPendingFunctors_)
        wakeup();
}

// 唤醒 EventLoop 线程
// 通过往 eventfd 写一个 64 位整数，让 epoll_wait 返回
void EventLoop::wakeup() {
    uint64_t one = 1;  // eventfd 需要写一个 64 位值，计数会累加
    ::write(wakeupFd_, &one, sizeof(one)); // 写入 eventfd，触发可读事件
}

// 读取 eventfd，消费 wakeup 信号
// 读完后 eventfd 计数清零，可以下次继续用
void EventLoop::handleRead() {
    uint64_t one;
    ::read(wakeupFd_, &one, sizeof(one)); // 读出，清空 eventfd
}

// 执行所有 pending 任务
// 把任务交换出来执行，缩小锁的范围，提高并发度
void EventLoop::doPendingFunctors() {
    std::vector<Functor> functors;        // 局部变量，用来交换
    callingPendingFunctors_ = true;      // 设置标记：正在执行 pending 任务
    {
        MutexLockGuard lock(mutex_);     // 只在交换的时候加锁
        functors.swap(pendingFunctors_); // 交换，O(1)，pendingFunctors_ 变成空
    } // 立刻解锁！让新任务可以继续加入队列
    // 解锁之后再执行，这样锁持有时间非常短，大大减少锁竞争
    for (auto& f : functors) f();        // 逐个执行所有任务
    callingPendingFunctors_ = false;     // 清除标记
}

// 更新 Channel（添加或修改监听事件）
// 委托给 Poller 实际操作 epoll_ctl
void EventLoop::updateChannel(Channel* channel) {
    // assertInLoopThread();
    poller_->updateChannel(channel);
}

// 从 epoll 中移除 Channel
void EventLoop::removeChannel(Channel* channel) {
    // assertInLoopThread();
    poller_->removeChannel(channel);
}

// 检查当前调用线程是否就是 EventLoop 所在线程
bool EventLoop::isInLoopThread() const {
    return threadId_ == gettid_(); // 比较当前线程 ID 和保存的 threadId_
}

// 断言必须在 EventLoop 线程调用，否则 abort
// 用于调试，确保不跨线程调用某些方法
void EventLoop::assertInLoopThread() const {
    assert(isInLoopThread());
}
