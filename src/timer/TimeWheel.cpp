#include "TimeWheel.h"
#include <cassert>

TimeWheel::TimeWheel()
    : wheel_(kSlots), current_(0), nextId_(1)
{}

int TimeWheel::addTimer(int timeoutSec, Callback cb) {
    int id  = nextId_++;
    int steps    = timeoutSec / kInterval;
    int rotation = steps / kSlots;
    int slot     = (current_ + steps % kSlots) % kSlots;

    auto entry = std::make_shared<Entry>(id, rotation, std::move(cb));
    wheel_[slot].insert(entry);
    timers_[id] = entry;
    return id;
}

void TimeWheel::refreshTimer(int id, int timeoutSec) {
    auto it = timers_.find(id);
    if (it == timers_.end()) return;

    // 先保存 shared_ptr，再 erase，避免迭代器失效后访问
    EntryPtr old = it->second;
    old->cancelled = true;
    timers_.erase(it);
    addTimer(timeoutSec, old->cb);
}

void TimeWheel::cancelTimer(int id) {
    auto it = timers_.find(id);
    if (it == timers_.end()) return;
    it->second->cancelled = true;
    timers_.erase(it);
}

void TimeWheel::tick() {
    // 取出当前槽中所有条目
    auto& slot = wheel_[current_];
    std::unordered_set<EntryPtr> toProcess;
    toProcess.swap(slot);

    for (auto& entry : toProcess) {
        if (entry->cancelled) continue;
        if (entry->rotation > 0) {
            // 还未到期，rotation 减一，放回槽中
            --entry->rotation;
            slot.insert(entry);
        } else {
            // 触发回调
            entry->cb();
            timers_.erase(entry->id);
        }
    }

    current_ = (current_ + 1) % kSlots;
}
