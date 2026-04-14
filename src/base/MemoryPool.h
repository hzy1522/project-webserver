#pragma once
#include <cstdlib>
#include <cstring>
#include <cassert>
#include <new>
#include "Mutex.h"

// 参考 STL 二级空间配置器设计的内存池
// 对 <= 512 字节的小对象使用 freelist，大对象直接 malloc
class MemoryPool {
public:
    static constexpr size_t kMaxBytes    = 512;
    static constexpr size_t kNFreeLists  = 64;   // kMaxBytes / kAlign
    static constexpr size_t kAlign       = 8;
    static constexpr size_t kChunkObjs   = 20;   // 每次向 heap 申请的对象数

    static MemoryPool& instance() {
        static MemoryPool pool;
        return pool;
    }

    void* allocate(size_t bytes) {
        if (bytes > kMaxBytes) {
            return std::malloc(bytes);
        }
        size_t idx = freelistIndex(bytes);
        MutexLockGuard lock(mutex_);
        Obj* result = freeList_[idx];
        if (result == nullptr) {
            return refill(roundUp(bytes));
        }
        freeList_[idx] = result->next;
        return result;
    }

    void deallocate(void* p, size_t bytes) {
        if (bytes > kMaxBytes) {
            std::free(p);
            return;
        }
        size_t idx = freelistIndex(bytes);
        Obj* node = static_cast<Obj*>(p);
        MutexLockGuard lock(mutex_);
        node->next    = freeList_[idx];
        freeList_[idx] = node;
    }

    void* reallocate(void* p, size_t oldBytes, size_t newBytes) {
        void* result = allocate(newBytes);
        size_t copyBytes = (oldBytes < newBytes) ? oldBytes : newBytes;
        std::memcpy(result, p, copyBytes);
        deallocate(p, oldBytes);
        return result;
    }

private:
    union Obj {
        Obj*  next;
        char  data[1];
    };

    MemoryPool() : startFree_(nullptr), endFree_(nullptr), heapSize_(0) {
        std::memset(freeList_, 0, sizeof(freeList_));
    }

    static size_t roundUp(size_t bytes) {
        return (bytes + kAlign - 1) & ~(kAlign - 1);
    }

    static size_t freelistIndex(size_t bytes) {
        return (bytes + kAlign - 1) / kAlign - 1;
    }

    // 填充 freelist，返回第一个可用对象
    void* refill(size_t n) {
        int nObjs = kChunkObjs;
        char* chunk = chunkAlloc(n, nObjs);
        if (nObjs == 1) return chunk;

        size_t idx = freelistIndex(n);
        // 将剩余对象串入 freelist
        Obj* cur  = reinterpret_cast<Obj*>(chunk + n);
        Obj* next;
        freeList_[idx] = cur;
        for (int i = 1; ; ++i) {
            next = reinterpret_cast<Obj*>(reinterpret_cast<char*>(cur) + n);
            if (i == nObjs - 1) { cur->next = nullptr; break; }
            cur->next = next;
            cur = next;
        }
        return chunk;
    }

    // 从内存池分配 nObjs 个大小为 size 的连续内存
    char* chunkAlloc(size_t size, int& nObjs) {
        size_t totalBytes = size * nObjs;
        size_t leftBytes  = endFree_ - startFree_;

        if (leftBytes >= totalBytes) {
            char* result = startFree_;
            startFree_  += totalBytes;
            return result;
        }
        if (leftBytes >= size) {
            nObjs = static_cast<int>(leftBytes / size);
            char* result = startFree_;
            startFree_  += size * nObjs;
            return result;
        }
        // 将残余内存放入对应 freelist
        if (leftBytes > 0) {
            size_t idx = freelistIndex(leftBytes);
            reinterpret_cast<Obj*>(startFree_)->next = freeList_[idx];
            freeList_[idx] = reinterpret_cast<Obj*>(startFree_);
        }
        size_t bytesToGet = 2 * totalBytes + roundUp(heapSize_ >> 4);
        startFree_ = static_cast<char*>(std::malloc(bytesToGet));
        if (startFree_ == nullptr) {
            // 尝试从更大 freelist 中回收
            for (size_t i = size; i <= kMaxBytes; i += kAlign) {
                size_t idx = freelistIndex(i);
                if (freeList_[idx]) {
                    startFree_ = reinterpret_cast<char*>(freeList_[idx]);
                    endFree_   = startFree_ + i;
                    freeList_[idx] = freeList_[idx]->next;
                    return chunkAlloc(size, nObjs);
                }
            }
            endFree_ = nullptr;
            throw std::bad_alloc();
        }
        heapSize_ += bytesToGet;
        endFree_   = startFree_ + bytesToGet;
        return chunkAlloc(size, nObjs);
    }

    Obj*      freeList_[kNFreeLists];
    char*     startFree_;
    char*     endFree_;
    size_t    heapSize_;
    MutexLock mutex_;
};

// STL 风格分配器适配器
template <typename T>
class PoolAllocator {
public:
    using value_type = T;

    PoolAllocator() = default;
    template <typename U>
    PoolAllocator(const PoolAllocator<U>&) noexcept {}

    T* allocate(size_t n) {
        return static_cast<T*>(MemoryPool::instance().allocate(n * sizeof(T)));
    }
    void deallocate(T* p, size_t n) {
        MemoryPool::instance().deallocate(p, n * sizeof(T));
    }
};

template <typename T, typename U>
bool operator==(const PoolAllocator<T>&, const PoolAllocator<U>&) { return true; }
template <typename T, typename U>
bool operator!=(const PoolAllocator<T>&, const PoolAllocator<U>&) { return false; }
