#include "RedisPool.h"
#include <stdexcept>
#include <cstdarg>
#include <cstring>
#include <sstream>

// ── RedisConn ─────────────────────────────────────────────────────

RedisConn::RedisConn(const RedisConfig& cfg) : cfg_(cfg) {
    timeval tv{ cfg.timeout, 0 };
    ctx_ = redisConnectWithTimeout(cfg.host.c_str(), cfg.port, tv);

    if (!ctx_ || ctx_->err) {
        std::string err = ctx_ ? ctx_->errstr : "connection allocation failed";
        if (ctx_) redisFree(ctx_);
        throw std::runtime_error("Redis connect failed: " + err);
    }

    // 认证
    if (!cfg.password.empty()) {
        redisReply* r = (redisReply*)redisCommand(ctx_, "AUTH %s",
                                                   cfg.password.c_str());
        if (!r || r->type == REDIS_REPLY_ERROR) {
            std::string e = r ? r->str : "auth error";
            if (r) freeReplyObject(r);
            redisFree(ctx_);
            throw std::runtime_error("Redis AUTH failed: " + e);
        }
        freeReplyObject(r);
    }

    // 选择数据库
    if (cfg.db != 0) {
        redisReply* r = (redisReply*)redisCommand(ctx_, "SELECT %d", cfg.db);
        if (r) freeReplyObject(r);
    }
}

RedisConn::~RedisConn() {
    if (ctx_) redisFree(ctx_);
}

// ── String 命令实现 ───────────────────────────────────────────────

std::optional<std::string> RedisConn::get(const std::string& key) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "GET %s", key.c_str());
    if (!r) return std::nullopt;
    std::optional<std::string> result;
    if (r->type == REDIS_REPLY_STRING)
        result = std::string(r->str, r->len);
    freeReplyObject(r);
    return result;
}

bool RedisConn::set(const std::string& key, const std::string& val, int ttlSec) {
    redisReply* r;
    if (ttlSec > 0)
        r = (redisReply*)redisCommand(ctx_, "SET %s %b EX %d",
                                       key.c_str(), val.data(), val.size(), ttlSec);
    else
        r = (redisReply*)redisCommand(ctx_, "SET %s %b",
                                       key.c_str(), val.data(), val.size());
    bool ok = r && r->type == REDIS_REPLY_STATUS &&
              std::string(r->str) == "OK";
    if (r) freeReplyObject(r);
    return ok;
}

bool RedisConn::del(const std::string& key) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "DEL %s", key.c_str());
    bool ok = r && r->integer > 0;
    if (r) freeReplyObject(r);
    return ok;
}

bool RedisConn::exists(const std::string& key) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "EXISTS %s", key.c_str());
    bool ok = r && r->integer > 0;
    if (r) freeReplyObject(r);
    return ok;
}

long long RedisConn::incr(const std::string& key) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "INCR %s", key.c_str());
    long long val = r ? r->integer : 0;
    if (r) freeReplyObject(r);
    return val;
}

long long RedisConn::decr(const std::string& key) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "DECR %s", key.c_str());
    long long val = r ? r->integer : 0;
    if (r) freeReplyObject(r);
    return val;
}

// ── Hash 命令实现 ─────────────────────────────────────────────────

bool RedisConn::hset(const std::string& key, const std::string& field,
                      const std::string& val) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "HSET %s %s %b",
                                               key.c_str(), field.c_str(),
                                               val.data(), val.size());
    bool ok = r && r->type != REDIS_REPLY_ERROR;
    if (r) freeReplyObject(r);
    return ok;
}

std::optional<std::string> RedisConn::hget(const std::string& key,
                                             const std::string& field) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "HGET %s %s",
                                               key.c_str(), field.c_str());
    std::optional<std::string> result;
    if (r && r->type == REDIS_REPLY_STRING)
        result = std::string(r->str, r->len);
    if (r) freeReplyObject(r);
    return result;
}

bool RedisConn::hdel(const std::string& key, const std::string& field) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "HDEL %s %s",
                                               key.c_str(), field.c_str());
    bool ok = r && r->integer > 0;
    if (r) freeReplyObject(r);
    return ok;
}

std::vector<std::pair<std::string,std::string>>
RedisConn::hgetall(const std::string& key) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "HGETALL %s", key.c_str());
    std::vector<std::pair<std::string,std::string>> result;
    if (r && r->type == REDIS_REPLY_ARRAY) {
        for (size_t i = 0; i + 1 < r->elements; i += 2) {
            result.emplace_back(
                std::string(r->element[i]->str, r->element[i]->len),
                std::string(r->element[i+1]->str, r->element[i+1]->len));
        }
    }
    if (r) freeReplyObject(r);
    return result;
}

// ── List 命令实现 ─────────────────────────────────────────────────

long long RedisConn::lpush(const std::string& key, const std::string& val) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "LPUSH %s %b",
                                               key.c_str(), val.data(), val.size());
    long long len = r ? r->integer : 0;
    if (r) freeReplyObject(r);
    return len;
}

long long RedisConn::rpush(const std::string& key, const std::string& val) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "RPUSH %s %b",
                                               key.c_str(), val.data(), val.size());
    long long len = r ? r->integer : 0;
    if (r) freeReplyObject(r);
    return len;
}

std::optional<std::string> RedisConn::lpop(const std::string& key) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "LPOP %s", key.c_str());
    std::optional<std::string> result;
    if (r && r->type == REDIS_REPLY_STRING)
        result = std::string(r->str, r->len);
    if (r) freeReplyObject(r);
    return result;
}

std::optional<std::string> RedisConn::rpop(const std::string& key) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "RPOP %s", key.c_str());
    std::optional<std::string> result;
    if (r && r->type == REDIS_REPLY_STRING)
        result = std::string(r->str, r->len);
    if (r) freeReplyObject(r);
    return result;
}

std::vector<std::string> RedisConn::lrange(const std::string& key,
                                              int start, int stop) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "LRANGE %s %d %d",
                                               key.c_str(), start, stop);
    std::vector<std::string> result;
    if (r && r->type == REDIS_REPLY_ARRAY) {
        for (size_t i = 0; i < r->elements; ++i)
            result.emplace_back(r->element[i]->str, r->element[i]->len);
    }
    if (r) freeReplyObject(r);
    return result;
}

// ── TTL ──────────────────────────────────────────────────────────

bool RedisConn::expire(const std::string& key, int ttlSec) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "EXPIRE %s %d",
                                               key.c_str(), ttlSec);
    bool ok = r && r->integer == 1;
    if (r) freeReplyObject(r);
    return ok;
}

long long RedisConn::ttl(const std::string& key) {
    redisReply* r = (redisReply*)redisCommand(ctx_, "TTL %s", key.c_str());
    long long val = r ? r->integer : -2;
    if (r) freeReplyObject(r);
    return val;
}

bool RedisConn::ping() {
    redisReply* r = (redisReply*)redisCommand(ctx_, "PING");
    bool ok = r && r->type == REDIS_REPLY_STATUS &&
              std::string(r->str) == "PONG";
    if (r) freeReplyObject(r);
    return ok;
}

// ── RedisPool ─────────────────────────────────────────────────────

void RedisPool::init(const RedisConfig& cfg) {
    MutexLockGuard lock(mutex_);
    if (initialized_) return;
    cfg_ = cfg;
    for (int i = 0; i < cfg.poolSize; ++i) {
        auto* conn = new RedisConn(cfg);
        allConns_.push_back(conn);
        idle_.push(conn);
    }
    initialized_ = true;
}

void RedisPool::shutdown() {
    MutexLockGuard lock(mutex_);
    stopped_ = true;
    cond_.notifyAll();
    for (auto* c : allConns_) delete c;
    allConns_.clear();
    while (!idle_.empty()) idle_.pop();
}

RedisPool::ConnGuard RedisPool::acquire() {
    MutexLockGuard lock(mutex_);
    while (idle_.empty() && !stopped_)
        cond_.wait();
    if (stopped_) throw std::runtime_error("RedisPool stopped");
    RedisConn* conn = idle_.front();
    idle_.pop();
    return ConnGuard(*this, conn);
}

void RedisPool::release(RedisConn* conn) {
    if (!conn) return;
    MutexLockGuard lock(mutex_);
    idle_.push(conn);
    cond_.notify();
}

int RedisPool::idleCount() {
    MutexLockGuard lock(mutex_);
    return static_cast<int>(idle_.size());
}
