#pragma once
#include <vector>
#include <unordered_map>
#include <sys/epoll.h>

class Channel;
class EventLoop;

// 基于 epoll ET 模式的 IO 多路复用封装
class Poller {
public:
    using ChannelList = std::vector<Channel*>;

    explicit Poller(EventLoop* loop);
    ~Poller();

    // 等待 IO 事件，返回发生事件的 Channel 列表
    void poll(int timeoutMs, ChannelList& activeChannels);

    void updateChannel(Channel* channel);
    void removeChannel(Channel* channel);

private:
    static const int kInitEventListSize = 16;
    static const int kNew     = -1;  // channel 未加入 epoll
    static const int kAdded   =  1;  // channel 已加入 epoll
    static const int kDeleted =  2;  // channel 已从 epoll 删除

    void fillActiveChannels(int numEvents, ChannelList& activeChannels) const;
    void update(int operation, Channel* channel);

    using EventList    = std::vector<epoll_event>;
    using ChannelMap   = std::unordered_map<int, Channel*>;

    EventLoop*  ownerLoop_;
    int         epollfd_;
    EventList   events_;
    ChannelMap  channels_;
};
