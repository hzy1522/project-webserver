#pragma once
#include <hiredis/hiredis.h>
#include <string>
#include <vector>
#include <queue>
#include <optional>
#include <stdexcept>
#include "../base/Mutex.h"

// Redis 配置
struct RedisConfig {
    std::string host     = "127.0.0.1";
    int         port     = 6379;
    std::string password = "";  // 空=不认证
    int         db       = 0;   // 默认数据库
    int         poolSize = 8;
    int         timeout  = 3;   // 连接超时（秒）
};

// 单个 Redis 连接的 RAII 封装
class RedisConn {
public:
    explicit RedisConn(const RedisConfig& cfg);
    ~RedisConn();

    RedisConn(const RedisConn&) = delete;
    RedisConn& operator=(const RedisConn&) = delete;

    // ── String 命令 ──────────────────────────────────────
    std::optional<std::string> get(const std::string& key);
    bool set(const std::string& key, const std::string& val, int ttlSec = 0);
    bool del(const std::string& key);
    bool exists(const std::string& key);
    long long incr(const std::string& key);
    long long decr(const std::string& key);

    // ── Hash 命令 ────────────────────────────────────────
    bool hset(const std::string& key, const std::string& field,
              const std::string& val);
    std::optional<std::string> hget(const std::string& key,
                                    const std::string& field);
    bool hdel(const std::string& key, const std::string& field);
    std::vector<std::pair<std::string,std::string>> hgetall(const std::string& key);

    // ── List 命令 ────────────────────────────────────────
    long long lpush(const std::string& key, const std::string& val);
    long long rpush(const std::string& key, const std::string& val);
    std::optional<std::string> lpop(const std::string& key);
    std::optional<std::string> rpop(const std::string& key);
    std::vector<std::string> lrange(const std::string& key, int start, int stop);

    // ── Set 过期时间 ─────────────────────────────────────
    bool expire(const std::string& key, int ttlSec);
    long long ttl(const std::string& key);

    bool ping();

private:
    redisReply* exec(const char* fmt, ...);  // 通用命令执行（va_list）
    void checkReply(redisReply* r, const std::string& cmd);
    void freeReply(redisReply* r);

    redisContext* ctx_;
    RedisConfig   cfg_;
};

// ── Redis 连接池 ──────────────────────────────────────────────────
class RedisPool {
public:
    static RedisPool& instance() {
        static RedisPool pool;
        return pool;
    }

    void init(const RedisConfig& cfg);
    void shutdown();

    class ConnGuard {
    public:
        ConnGuard(RedisPool& pool, RedisConn* conn)
            : pool_(pool), conn_(conn) {}
        ~ConnGuard() { pool_.release(conn_); }

        ConnGuard(const ConnGuard&) = delete;
        ConnGuard& operator=(const ConnGuard&) = delete;

        RedisConn* operator->() { return conn_; }
        RedisConn& operator*()  { return *conn_; }

    private:
        RedisPool& pool_;
        RedisConn* conn_;
    };

    ConnGuard acquire();
    int idleCount();

private:
    RedisPool() : initialized_(false), stopped_(false) {}
    void release(RedisConn* conn);

    RedisConfig                 cfg_;
    std::vector<RedisConn*>     allConns_;
    std::queue<RedisConn*>      idle_;
    MutexLock                   mutex_;
    Condition                   cond_{ mutex_ };
    bool                        initialized_;
    bool                        stopped_;
};
