#pragma once
#include <atomic>
#include <pthread.h>
#include <cassert>

// 基于原子操作的自旋锁
class SpinLock {
public:
    SpinLock() : flag_(false) {}
    SpinLock(const SpinLock&) = delete;
    SpinLock& operator=(const SpinLock&) = delete;

    void lock() {
        bool expected = false;
        while (!flag_.compare_exchange_weak(
                expected, true,
                std::memory_order_acquire,
                std::memory_order_relaxed)) {
            expected = false;
        }
    }

    void unlock() {
        flag_.store(false, std::memory_order_release);
    }

private:
    std::atomic<bool> flag_;
};

// POSIX 互斥锁封装
class MutexLock {
public:
    MutexLock()  { pthread_mutex_init(&mutex_, nullptr); }
    ~MutexLock() { pthread_mutex_destroy(&mutex_); }
    MutexLock(const MutexLock&) = delete;
    MutexLock& operator=(const MutexLock&) = delete;

    void lock()   { pthread_mutex_lock(&mutex_); }
    void unlock() { pthread_mutex_unlock(&mutex_); }
    pthread_mutex_t* raw() { return &mutex_; }

private:
    pthread_mutex_t mutex_;
};

// RAII 锁守卫
class MutexLockGuard {
public:
    explicit MutexLockGuard(MutexLock& m) : mutex_(m) { mutex_.lock(); }
    ~MutexLockGuard() { mutex_.unlock(); }
    MutexLockGuard(const MutexLockGuard&) = delete;
    MutexLockGuard& operator=(const MutexLockGuard&) = delete;

private:
    MutexLock& mutex_;
};

// 条件变量
class Condition {
public:
    explicit Condition(MutexLock& m) : mutex_(m) {
        pthread_cond_init(&cond_, nullptr);
    }
    ~Condition() { pthread_cond_destroy(&cond_); }
    Condition(const Condition&) = delete;
    Condition& operator=(const Condition&) = delete;

    void wait()      { pthread_cond_wait(&cond_, mutex_.raw()); }
    void notify()    { pthread_cond_signal(&cond_); }
    void notifyAll() { pthread_cond_broadcast(&cond_); }

private:
    MutexLock&      mutex_;
    pthread_cond_t  cond_;
};
