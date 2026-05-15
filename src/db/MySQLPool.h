#pragma once                        // 防止头文件重复包含
#include <mysql/mysql.h>              // MySQL C API 官方头文件
#include <string>                     // C++ 标准字符串库
#include <vector>                     // 动态数组容器，存多行查询结果
#include <queue>                      // 队列容器，实现FIFO空闲连接管理
#include <memory>                     // 智能指针相关（本文件暂未直接使用）
#include <functional>                 // 函数对象相关（本文件暂未直接使用）
#include <stdexcept>                  // 标准异常类，用于抛出数据库错误
#include "../base/Mutex.h"            // 项目自定义互斥锁和条件变量封装

// 一行查询结果：列名 → 值
using Row    = std::vector<std::string>;  // 单行结果：每列按顺序存储为string
using Result = std::vector<Row>;          // 完整结果集：多行组成的二维数组

// MySQL 连接配置
struct MySQLConfig {
    std::string host     = "127.0.0.1";  // MySQL服务器IP地址，默认本地回环
    std::string user     = "root";        // 数据库用户名，默认root
    std::string password = "";            // 数据库密码，默认空
    std::string dbname   = "webserver";   // 默认连接的数据库名
    uint16_t    port     = 3306;          // MySQL服务端口，默认3306
    int         poolSize = 10;            // 连接池大小：预先创建的连接总数
    int         timeout  = 30;            // 连接超时秒数
};

// 单个 MySQL 连接的 RAII 封装
class MySQLConn {
public:
    explicit MySQLConn(const MySQLConfig& cfg);  // 构造函数：根据配置创建连接
    ~MySQLConn();                                 // 析构函数：自动关闭连接释放资源

    MySQLConn(const MySQLConn&) = delete;         // 禁止拷贝构造（连接不可复制）
    MySQLConn& operator=(const MySQLConn&) = delete;  // 禁止拷贝赋值

    // SELECT 查询 → 返回结果集
    Result query(const std::string& sql);         // 执行SELECT语句，返回二维数组结果

    // INSERT / UPDATE / DELETE → 返回影响行数
    int execute(const std::string& sql);          // 执行写操作SQL，返回受影响行数

    // 获取最后插入的自增 ID
    uint64_t lastInsertId();                      // 返回INSERT后生成的自增主键ID

    // 转义字符串（防 SQL 注入）
    std::string escape(const std::string& raw);   // 对用户输入进行SQL特殊字符转义

    MYSQL* raw() { return conn_; }                // 获取原生MySQL连接指针（高级用法）

    bool ping();                                  // 检测连接是否还活着（超时断开检测）
    void reconnect(const MySQLConfig& cfg);       // 连接断开时重新建立连接

private:
    MYSQL*      conn_;                            // 原生MySQL C API连接句柄
    MySQLConfig cfg_;                             // 保存连接配置用于重连
};

// ── MySQL 连接池 ──────────────────────────────────────────────────
// 线程安全，基于条件变量阻塞等待可用连接
class MySQLPool {
public:
    // 获取全局单例
    static MySQLPool& instance() {                // 懒汉式单例模式（C++11线程安全）
        static MySQLPool pool;                    // 静态局部变量：第一次调用才初始化
        return pool;                              // 返回全局唯一的连接池实例
    }

    void init(const MySQLConfig& cfg);            // 初始化连接池，创建指定数量连接
    void shutdown();                              // 优雅关闭，释放所有连接资源

    // RAII 连接守卫：作用域结束自动归还连接
    class ConnGuard {
    public:
        ConnGuard(MySQLPool& pool, MySQLConn* conn)  // 构造：绑定池和连接
            : pool_(pool), conn_(conn) {}
        ~ConnGuard() { pool_.release(conn_); }        // 析构：自动将连接归还到池中

        ConnGuard(const ConnGuard&) = delete;         // 禁止拷贝
        ConnGuard& operator=(const ConnGuard&) = delete;

        MySQLConn* operator->() { return conn_; }     // 箭头运算符重载：像指针一样使用
        MySQLConn& operator*()  { return *conn_; }    // 解引用运算符重载

    private:
        MySQLPool& pool_;                             // 所属连接池的引用
        MySQLConn* conn_;                             // 实际持有的数据库连接
    };

    // 获取一个连接（阻塞直到有空闲连接）
    ConnGuard acquire();                            // 阻塞获取连接，返回RAII守卫对象

    int poolSize()  const { return cfg_.poolSize; } // 返回连接池总大小
    int idleCount();                                // 返回当前空闲连接数量

private:
    MySQLPool() : initialized_(false), stopped_(false) {}  // 私有构造：单例模式

    void release(MySQLConn* conn);                  // 内部方法：将连接归还到空闲队列
    MySQLConn* getRaw();                            // 内部方法：获取原始连接指针

    MySQLConfig                       cfg_;         // 连接池配置信息
    std::vector<MySQLConn*>           allConns_;    // 所有连接（池的所有权：负责销毁）
    std::queue<MySQLConn*>            idle_;         // 空闲连接队列：FIFO管理
    MutexLock                         mutex_;        // 互斥锁：保护共享资源并发访问
    Condition                         cond_{ mutex_ }; // 条件变量：线程阻塞等待空闲连接
    bool                              initialized_;  // 是否已初始化标志
    bool                              stopped_;      // 是否已关闭标志
};
