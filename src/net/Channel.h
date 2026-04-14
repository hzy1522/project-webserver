#pragma once
#include <functional>
#include <memory>

class EventLoop;

// Channel 封装一个 fd 和它关注的 IO 事件及回调
// Channel 不拥有 fd 的生命期
class Channel {
public:
    using EventCallback = std::function<void()>;

    Channel(EventLoop* loop, int fd);
    ~Channel();

    void handleEvent();

    void setReadCallback (EventCallback cb) { readCallback_  = std::move(cb); }
    void setWriteCallback(EventCallback cb) { writeCallback_ = std::move(cb); }
    void setCloseCallback(EventCallback cb) { closeCallback_ = std::move(cb); }
    void setErrorCallback(EventCallback cb) { errorCallback_ = std::move(cb); }

    int  fd()     const { return fd_; }
    int  events() const { return events_; }
    void setRevents(int revt) { revents_ = revt; }
    bool isNoneEvent() const { return events_ == kNoneEvent; }

    void enableReading()  { events_ |= kReadEvent;  update(); }
    void disableReading() { events_ &= ~kReadEvent; update(); }
    void enableWriting()  { events_ |= kWriteEvent; update(); }
    void disableWriting() { events_ &= ~kWriteEvent; update(); }
    void disableAll()     { events_ = kNoneEvent;   update(); }
    bool isWriting() const { return events_ & kWriteEvent; }
    bool isReading() const { return events_ & kReadEvent;  }

    // 供 Poller 使用：-1=新增, 1=已加入, 2=已删除
    int  index() const   { return index_; }
    void setIndex(int i) { index_ = i; }

    EventLoop* ownerLoop() { return loop_; }
    void remove();

    // 防止 Channel 在 handleEvent 期间被销毁
    void tie(const std::shared_ptr<void>& obj);

private:
    void update();
    void handleEventWithGuard();

    static const int kNoneEvent  = 0;
    static const int kReadEvent;
    static const int kWriteEvent;

    EventLoop*    loop_;
    const int     fd_;
    int           events_;
    int           revents_;
    int           index_;

    bool                     tied_;
    std::weak_ptr<void>      tie_;
    bool                     eventHandling_;

    EventCallback readCallback_;
    EventCallback writeCallback_;
    EventCallback closeCallback_;
    EventCallback errorCallback_;
};
