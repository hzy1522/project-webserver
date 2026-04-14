#include "MySQLPool.h"
#include <stdexcept>
#include <cstring>

// ── MySQLConn ─────────────────────────────────────────────────────

MySQLConn::MySQLConn(const MySQLConfig& cfg) : cfg_(cfg) {
    conn_ = mysql_init(nullptr);
    if (!conn_) throw std::runtime_error("mysql_init failed");

    // 设置连接超时
    unsigned int timeout = cfg.timeout;
    mysql_options(conn_, MYSQL_OPT_CONNECT_TIMEOUT, &timeout);
    // 断连后自动重连
    bool reconnect = true;
    mysql_options(conn_, MYSQL_OPT_RECONNECT, &reconnect);
    // UTF-8 字符集（支持中文）
    mysql_options(conn_, MYSQL_SET_CHARSET_NAME, "utf8mb4");

    if (!mysql_real_connect(conn_,
                            cfg.host.c_str(),
                            cfg.user.c_str(),
                            cfg.password.c_str(),
                            cfg.dbname.c_str(),
                            cfg.port,
                            nullptr, 0)) {
        std::string err = mysql_error(conn_);
        mysql_close(conn_);
        throw std::runtime_error("MySQL connect failed: " + err);
    }

    // 设置字符集（确保中文正常）
    mysql_set_character_set(conn_, "utf8mb4");
}

MySQLConn::~MySQLConn() {
    if (conn_) mysql_close(conn_);
}

Result MySQLConn::query(const std::string& sql) {
    if (mysql_query(conn_, sql.c_str())) {
        throw std::runtime_error("MySQL query failed: " +
                                  std::string(mysql_error(conn_)));
    }

    MYSQL_RES* res = mysql_store_result(conn_);
    if (!res) {
        // 可能是 INSERT/UPDATE（没有结果集）
        if (mysql_field_count(conn_) == 0) return {};
        throw std::runtime_error("mysql_store_result failed: " +
                                  std::string(mysql_error(conn_)));
    }

    Result result;
    MYSQL_ROW row;
    unsigned int numFields = mysql_num_fields(res);

    while ((row = mysql_fetch_row(res))) {
        unsigned long* lengths = mysql_fetch_lengths(res);
        Row r;
        for (unsigned int i = 0; i < numFields; ++i) {
            r.push_back(row[i] ? std::string(row[i], lengths[i]) : "NULL");
        }
        result.push_back(std::move(r));
    }

    mysql_free_result(res);
    return result;
}

int MySQLConn::execute(const std::string& sql) {
    if (mysql_query(conn_, sql.c_str())) {
        throw std::runtime_error("MySQL execute failed: " +
                                  std::string(mysql_error(conn_)));
    }
    return static_cast<int>(mysql_affected_rows(conn_));
}

uint64_t MySQLConn::lastInsertId() {
    return mysql_insert_id(conn_);
}

std::string MySQLConn::escape(const std::string& raw) {
    std::string buf(raw.size() * 2 + 1, '\0');
    unsigned long len = mysql_real_escape_string(conn_,
                                                  buf.data(),
                                                  raw.c_str(),
                                                  raw.size());
    buf.resize(len);
    return buf;
}

bool MySQLConn::ping() {
    return mysql_ping(conn_) == 0;
}

void MySQLConn::reconnect(const MySQLConfig& cfg) {
    if (conn_) mysql_close(conn_);
    cfg_  = cfg;
    conn_ = mysql_init(nullptr);
    unsigned int timeout = cfg.timeout;
    mysql_options(conn_, MYSQL_OPT_CONNECT_TIMEOUT, &timeout);
    mysql_options(conn_, MYSQL_SET_CHARSET_NAME, "utf8mb4");
    if (!mysql_real_connect(conn_, cfg.host.c_str(), cfg.user.c_str(),
                            cfg.password.c_str(), cfg.dbname.c_str(),
                            cfg.port, nullptr, 0)) {
        throw std::runtime_error("MySQL reconnect failed: " +
                                  std::string(mysql_error(conn_)));
    }
    mysql_set_character_set(conn_, "utf8mb4");
}

// ── MySQLPool ─────────────────────────────────────────────────────

void MySQLPool::init(const MySQLConfig& cfg) {
    MutexLockGuard lock(mutex_);
    if (initialized_) return;
    cfg_ = cfg;

    // mysql_library_init 须在创建任何连接前调用（非线程安全）
    mysql_library_init(0, nullptr, nullptr);

    for (int i = 0; i < cfg.poolSize; ++i) {
        auto* conn = new MySQLConn(cfg);
        allConns_.push_back(conn);
        idle_.push(conn);
    }
    initialized_ = true;
}

void MySQLPool::shutdown() {
    MutexLockGuard lock(mutex_);
    stopped_ = true;
    cond_.notifyAll();
    for (auto* c : allConns_) delete c;
    allConns_.clear();
    while (!idle_.empty()) idle_.pop();
    mysql_library_end();
}

MySQLConn* MySQLPool::getRaw() {
    MutexLockGuard lock(mutex_);
    while (idle_.empty() && !stopped_)
        cond_.wait();
    if (stopped_) throw std::runtime_error("MySQLPool stopped");
    MySQLConn* conn = idle_.front();
    idle_.pop();
    // 检测连接是否存活，断线则重连
    if (!conn->ping()) conn->reconnect(cfg_);
    return conn;
}

void MySQLPool::release(MySQLConn* conn) {
    if (!conn) return;
    MutexLockGuard lock(mutex_);
    idle_.push(conn);
    cond_.notify();
}

MySQLPool::ConnGuard MySQLPool::acquire() {
    return ConnGuard(*this, getRaw());
}

int MySQLPool::idleCount() {
    MutexLockGuard lock(mutex_);
    return static_cast<int>(idle_.size());
}
