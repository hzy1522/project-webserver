#pragma once
#include <mysql/mysql.h>
#include <string>
#include <vector>
#include <queue>
#include <memory>
#include <functional>
#include <stdexcept>
#include "../base/Mutex.h"

// 一行查询结果：列名 → 值
using Row    = std::vector<std::string>;
using Result = std::vector<Row>;

// MySQL 连接配置
struct MySQLConfig {
    std::string host     = "127.0.0.1";
    std::string user     = "root";
    std::string password = "";
    std::string dbname   = "webserver";
    uint16_t    port     = 3306;
    int         poolSize = 10;   // 连接池大小
    int         timeout  = 30;   // 连接超时（秒）
};

// 单个 MySQL 连接的 RAII 封装
class MySQLConn {
public:
    explicit MySQLConn(const MySQLConfig& cfg);
    ~MySQLConn();

    MySQLConn(const MySQLConn&) = delete;
    MySQLConn& operator=(const MySQLConn&) = delete;

    // SELECT 查询 → 返回结果集
    Result query(const std::string& sql);

    // INSERT / UPDATE / DELETE → 返回影响行数
    int execute(const std::string& sql);

    // 获取最后插入的自增 ID
    uint64_t lastInsertId();

    // 转义字符串（防 SQL 注入）
    std::string escape(const std::string& raw);

    MYSQL* raw() { return conn_; }

    bool ping();   // 检测连接是否还活着
    void reconnect(const MySQLConfig& cfg);  // 重连

private:
    MYSQL*      conn_;
    MySQLConfig cfg_;
};

// ── MySQL 连接池 ──────────────────────────────────────────────────
// 线程安全，基于条件变量阻塞等待可用连接
class MySQLPool {
public:
    // 获取全局单例
    static MySQLPool& instance() {
        static MySQLPool pool;
        return pool;
    }

    void init(const MySQLConfig& cfg);
    void shutdown();

    // RAII 连接守卫：作用域结束自动归还连接
    class ConnGuard {
    public:
        ConnGuard(MySQLPool& pool, MySQLConn* conn)
            : pool_(pool), conn_(conn) {}
        ~ConnGuard() { pool_.release(conn_); }

        ConnGuard(const ConnGuard&) = delete;
        ConnGuard& operator=(const ConnGuard&) = delete;

        MySQLConn* operator->() { return conn_; }
        MySQLConn& operator*()  { return *conn_; }

    private:
        MySQLPool& pool_;
        MySQLConn* conn_;
    };

    // 获取一个连接（阻塞直到有空闲连接）
    ConnGuard acquire();

    int poolSize()  const { return cfg_.poolSize; }
    int idleCount();

private:
    MySQLPool() : initialized_(false), stopped_(false) {}

    void release(MySQLConn* conn);
    MySQLConn* getRaw();

    MySQLConfig                       cfg_;
    std::vector<MySQLConn*>           allConns_;   // 所有连接（池的所有权）
    std::queue<MySQLConn*>            idle_;        // 空闲连接队列
    MutexLock                         mutex_;
    Condition                         cond_{ mutex_ };
    bool                              initialized_;
    bool                              stopped_;
};
