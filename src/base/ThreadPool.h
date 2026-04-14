#pragma once
#include <vector>
#include <queue>
#include <thread>
#include <functional>
#include <future>
#include <memory>
#include <stdexcept>
#include "Mutex.h"

// 固定大小线程池
class ThreadPool {
public:
    using Task = std::function<void()>;

    explicit ThreadPool(size_t threadNum = std::thread::hardware_concurrency())
        : stop_(false)
    {
        for (size_t i = 0; i < threadNum; ++i) {
            workers_.emplace_back([this] {
                while (true) {
                    Task task;
                    {
                        MutexLockGuard lock(mutex_);
                        while (!stop_ && tasks_.empty())
                            cond_.wait();
                        if (stop_ && tasks_.empty())
                            return;
                        task = std::move(tasks_.front());
                        tasks_.pop();
                    }
                    task();
                }
            });
        }
    }

    ~ThreadPool() {
        {
            MutexLockGuard lock(mutex_);
            stop_ = true;
        }
        cond_.notifyAll();
        for (auto& w : workers_)
            w.join();
    }

    template <typename F, typename... Args>
    auto submit(F&& f, Args&&... args)
        -> std::future<typename std::invoke_result_t<F, Args...>>
    {
        using RetType = typename std::invoke_result_t<F, Args...>;
        auto task = std::make_shared<std::packaged_task<RetType()>>(
            std::bind(std::forward<F>(f), std::forward<Args>(args)...));
        std::future<RetType> res = task->get_future();
        {
            MutexLockGuard lock(mutex_);
            if (stop_)
                throw std::runtime_error("submit on stopped ThreadPool");
            tasks_.emplace([task]() { (*task)(); });
        }
        cond_.notify();
        return res;
    }

    void run(Task task) {
        MutexLockGuard lock(mutex_);
        if (!stop_) {
            tasks_.push(std::move(task));
            cond_.notify();
        }
    }

    size_t size() const { return workers_.size(); }

private:
    std::vector<std::thread> workers_;
    std::queue<Task>         tasks_;
    MutexLock                mutex_;
    Condition                cond_{ mutex_ };
    bool                     stop_;
};
