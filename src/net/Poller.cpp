#include "Poller.h"
#include "Channel.h"
#include <unistd.h>
#include <cassert>
#include <cerrno>
#include <cstring>
#include <stdexcept>

Poller::Poller(EventLoop* loop)
    : ownerLoop_(loop),
      epollfd_(::epoll_create1(EPOLL_CLOEXEC)),
      events_(kInitEventListSize)
{
    if (epollfd_ < 0)
        throw std::runtime_error("epoll_create1 failed");
}

Poller::~Poller() {
    ::close(epollfd_);
}

void Poller::poll(int timeoutMs, ChannelList& activeChannels) {
    int numEvents = ::epoll_wait(epollfd_,
                                 events_.data(),
                                 static_cast<int>(events_.size()),
                                 timeoutMs);
    if (numEvents > 0) {
        fillActiveChannels(numEvents, activeChannels);
        if (static_cast<size_t>(numEvents) == events_.size())
            events_.resize(events_.size() * 2);
    } else if (numEvents < 0 && errno != EINTR) {
        // epoll_wait 被信号中断时 errno==EINTR，忽略即可
    }
}

void Poller::fillActiveChannels(int numEvents, ChannelList& activeChannels) const {
    for (int i = 0; i < numEvents; ++i) {
        Channel* ch = static_cast<Channel*>(events_[i].data.ptr);
        ch->setRevents(events_[i].events);
        activeChannels.push_back(ch);
    }
}

void Poller::updateChannel(Channel* channel) {
    int idx = channel->index();
    if (idx == kNew || idx == kDeleted) {
        if (idx == kNew) {
            channels_[channel->fd()] = channel;
        }
        channel->setIndex(kAdded);
        update(EPOLL_CTL_ADD, channel);
    } else {
        if (channel->isNoneEvent()) {
            update(EPOLL_CTL_DEL, channel);
            channel->setIndex(kDeleted);
        } else {
            update(EPOLL_CTL_MOD, channel);
        }
    }
}

void Poller::removeChannel(Channel* channel) {
    int fd  = channel->fd();
    int idx = channel->index();
    assert(idx == kAdded || idx == kDeleted);
    channels_.erase(fd);
    if (idx == kAdded)
        update(EPOLL_CTL_DEL, channel);
    channel->setIndex(kNew);
}

void Poller::update(int op, Channel* channel) {
    epoll_event ev{};
    // ET 模式 + EPOLLRDHUP 检测对端关闭
    ev.events   = channel->events() | EPOLLET | EPOLLRDHUP;
    ev.data.ptr = channel;
    ::epoll_ctl(epollfd_, op, channel->fd(), &ev);
}
