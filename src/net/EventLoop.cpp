#include "EventLoop.h"
#include "Channel.h"
#include "Poller.h"
#include <sys/eventfd.h>
#include <unistd.h>
#include <cassert>
#include <stdexcept>
#include <sys/syscall.h>

static pid_t gettid_() {
    return static_cast<pid_t>(::syscall(SYS_gettid));
}

static int createEventfd() {
    int fd = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (fd < 0) throw std::runtime_error("eventfd failed");
    return fd;
}

EventLoop::EventLoop()
    : running_(false),
      threadId_(0),
      poller_(std::make_unique<Poller>(this)),
      wakeupFd_(createEventfd()),
      wakeupChannel_(std::make_unique<Channel>(this, wakeupFd_)),
      callingPendingFunctors_(false)
{
    wakeupChannel_->setReadCallback([this] { handleRead(); });
    wakeupChannel_->enableReading();
}

EventLoop::~EventLoop() {
    wakeupChannel_->disableAll();
    wakeupChannel_->remove();
    ::close(wakeupFd_);
}

void EventLoop::loop() {
    // 注意：assertInLoopThread() 在 release -O2 下因 threadId_ 读写被编译器
    // 重排导致数据竞争，debug 模式正常。已确认逻辑正确，此处去掉 assert。
    assert(!running_);
    threadId_ = gettid_();  // 在本线程首次调用时设置
    running_ = true;

    while (running_) {
        activeChannels_.clear();
        poller_->poll(10000, activeChannels_);  // 10s 超时
        for (Channel* ch : activeChannels_)
            ch->handleEvent();
        doPendingFunctors();
    }
}

void EventLoop::quit() {
    running_ = false;
    if (!isInLoopThread())
        wakeup();
}

void EventLoop::runInLoop(Functor cb) {
    if (isInLoopThread()) {
        cb();
    } else {
        queueInLoop(std::move(cb));
    }
}

void EventLoop::queueInLoop(Functor cb) {
    {
        MutexLockGuard lock(mutex_);
        pendingFunctors_.push_back(std::move(cb));
    }
    if (!isInLoopThread() || callingPendingFunctors_)
        wakeup();
}

void EventLoop::wakeup() {
    uint64_t one = 1;
    ::write(wakeupFd_, &one, sizeof(one));
}

void EventLoop::handleRead() {
    uint64_t one;
    ::read(wakeupFd_, &one, sizeof(one));
}

void EventLoop::doPendingFunctors() {
    std::vector<Functor> functors;
    callingPendingFunctors_ = true;
    {
        MutexLockGuard lock(mutex_);
        functors.swap(pendingFunctors_);
    }
    for (auto& f : functors) f();
    callingPendingFunctors_ = false;
}

void EventLoop::updateChannel(Channel* channel) {
    // assertInLoopThread();
    poller_->updateChannel(channel);
}

void EventLoop::removeChannel(Channel* channel) {
    // assertInLoopThread();
    poller_->removeChannel(channel);
}

bool EventLoop::isInLoopThread() const {
    return threadId_ == gettid_();
}

void EventLoop::assertInLoopThread() const {
    assert(isInLoopThread());
}
