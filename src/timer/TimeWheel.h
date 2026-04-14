#pragma once
#include <functional>
#include <memory>
#include <unordered_set>
#include <vector>
#include <unordered_map>

// 时间轮实现：O(1) 添加/删除定时器
// 每秒推进一格，总时间范围 = kSlots 秒
class TimeWheel {
public:
    static constexpr int kSlots    = 60;    // 槽数（60秒覆盖范围）
    static constexpr int kInterval = 1;     // 每格间隔（秒）

    using Callback = std::function<void()>;

    TimeWheel();

    // 添加超时 timeoutSec 秒的条目，返回条目 id
    int  addTimer(int timeoutSec, Callback cb);
    // 刷新（重置超时），用于活跃连接续期
    void refreshTimer(int id, int timeoutSec);
    // 取消定时器
    void cancelTimer(int id);

    // 推进时间轮（每秒调用一次）
    void tick();

private:
    struct Entry {
        int      id;
        int      rotation;  // 需要转多少圈才触发
        Callback cb;
        bool     cancelled;
        Entry(int i, int r, Callback c)
            : id(i), rotation(r), cb(std::move(c)), cancelled(false) {}
    };
    using EntryPtr = std::shared_ptr<Entry>;

    std::vector<std::unordered_set<EntryPtr>> wheel_;
    std::unordered_map<int, EntryPtr>         timers_;  // id -> entry
    int    current_;   // 当前指针
    int    nextId_;
};
