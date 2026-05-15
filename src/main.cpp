#include <cstdio>
#include "net/EventLoop.h"
#include "http/HttpServer.h"
#include "http/HttpResponse.h"
#include "http/Codec.h"
#include "db/MySQLPool.h"
#include "db/RedisPool.h"
#include <csignal>
#include <iostream>
#include <string>
#include <thread>
#include <sstream>

static EventLoop* g_loop = nullptr;

void signalHandler(int sig) {
    std::cout << "\n[WebServer] 收到信号 " << sig << "，正在退出...\n";
    if (g_loop) g_loop->quit();
}

// ── 简单 JSON 构造工具（不依赖第三方库）────────────────────────
static std::string jsonStr(const std::string& s) {
    // 简单转义双引号和反斜杠
    std::string r = "\"";
    for (char c : s) {
        if (c == '"')  r += "\\\"";
        else if (c == '\\') r += "\\\\";
        else r += c;
    }
    return r + "\"";
}

static std::string makeJson(
    const std::vector<std::pair<std::string,std::string>>& kv) {
    std::ostringstream oss;
    oss << "{";
    for (size_t i = 0; i < kv.size(); ++i) {
        if (i) oss << ",";
        oss << jsonStr(kv[i].first) << ":" << jsonStr(kv[i].second);
    }
    oss << "}";
    return oss.str();
}

// ── 路由注册 ─────────────────────────────────────────────────────
static void registerRoutes(HttpServer& server) {

    // ── 测试接口 ──────────────────────────────────────────────────

    // GET /api/ping → 服务器健康检查
    server.get("/api/ping", [](const HttpRequest&, HttpResponse* resp,
                               const Router::Params&) {
        printf("[7] 执行业务 handler: /api/ping\n");
        resp->setStatusCode(HttpResponse::k200Ok);
        resp->setContentType("application/json; charset=utf-8");
        resp->setBody(R"({"status":"ok","message":"pong"})");
    });

    // ── MySQL 相关路由 ────────────────────────────────────────────

    // GET /api/users → 查询所有用户
    server.get("/api/users", [](const HttpRequest&, HttpResponse* resp,
                                const Router::Params&) {
        try {
            auto guard = MySQLPool::instance().acquire();
            auto rows  = guard->query("SELECT id, name, email, created_at FROM users ORDER BY id");

            std::ostringstream json;
            json << "[";
            for (size_t i = 0; i < rows.size(); ++i) {
                if (i) json << ",";
                json << makeJson({
                    {"id",         rows[i][0]},
                    {"name",       rows[i][1]},
                    {"email",      rows[i][2]},
                    {"created_at", rows[i][3]},
                });
            }
            json << "]";

            resp->setStatusCode(HttpResponse::k200Ok);
            resp->setContentType("application/json; charset=utf-8");
            resp->setBody(json.str());
        } catch (const std::exception& e) {
            resp->setStatusCode(HttpResponse::k500InternalError);
            resp->setContentType("application/json");
            resp->setBody(makeJson({{"error", e.what()}}));
        }
    });

    // GET /api/users/:id → 查询单个用户（先查 Redis 缓存，未命中再查 MySQL）
    server.get("/api/users/:id", [](const HttpRequest&, HttpResponse* resp,
                                    const Router::Params& params) {
        std::string id = params.count("id") ? params.at("id") : "";
        if (id.empty() || id.find_first_not_of("0123456789") != std::string::npos) {
            resp->setStatusCode(HttpResponse::k400BadRequest);
            resp->setBody(makeJson({{"error","invalid id"}}));
            return;
        }

        std::string cacheKey = "user:" + id;

        try {
            // 1. 查 Redis 缓存
            auto redis = RedisPool::instance().acquire();
            auto cached = redis->get(cacheKey);
            if (cached) {
                resp->addHeader("X-Cache", "HIT");
                resp->setStatusCode(HttpResponse::k200Ok);
                resp->setContentType("application/json; charset=utf-8");
                resp->setBody(*cached);
                return;
            }

            // 2. 缓存未命中，查 MySQL
            auto mysql = MySQLPool::instance().acquire();
            std::string sql = "SELECT id, name, email, created_at FROM users WHERE id="
                              + mysql->escape(id) + " LIMIT 1";
            auto rows = mysql->query(sql);

            if (rows.empty()) {
                // 缓存 404 结果（短 TTL 10 秒）防止缓存穿透
                std::string notFoundJson = makeJson({{"error","user not found"}});
                redis->set(cacheKey, notFoundJson, 10);
                resp->addHeader("X-Cache", "MISS");
                resp->setStatusCode(HttpResponse::k404NotFound);
                resp->setContentType("application/json; charset=utf-8");
                resp->setBody(notFoundJson);
                return;
            }

            std::string json = makeJson({
                {"id",         rows[0][0]},
                {"name",       rows[0][1]},
                {"email",      rows[0][2]},
                {"created_at", rows[0][3]},
            });

            // 3. 写入 Redis 缓存（TTL 300 秒）
            redis->set(cacheKey, json, 300);

            resp->addHeader("X-Cache", "MISS");
            resp->setStatusCode(HttpResponse::k200Ok);
            resp->setContentType("application/json; charset=utf-8");
            resp->setBody(json);

        } catch (const std::exception& e) {
            resp->setStatusCode(HttpResponse::k500InternalError);
            resp->setBody(makeJson({{"error", e.what()}}));
        }
    });

    // POST /api/users → 创建新用户
    // Body: name=张三&email=zhang@example.com
    server.post("/api/users", [](const HttpRequest& req, HttpResponse* resp,
                                  const Router::Params&) {
        // 解析简单的 application/x-www-form-urlencoded body
        auto parseForm = [](const std::string& body) {
            std::unordered_map<std::string,std::string> form;
            std::istringstream ss(body);
            std::string pair;
            while (std::getline(ss, pair, '&')) {
                auto pos = pair.find('=');
                if (pos != std::string::npos) {
                    std::string k = UrlCodec::decode(pair.substr(0, pos));
                    std::string v = UrlCodec::decode(pair.substr(pos + 1));
                    form[k] = v;
                }
            }
            return form;
        };

        auto form = parseForm(req.body());
        std::string name  = form.count("name")  ? form["name"]  : "";
        std::string email = form.count("email") ? form["email"] : "";

        if (name.empty() || email.empty()) {
            resp->setStatusCode(HttpResponse::k400BadRequest);
            resp->setContentType("application/json");
            resp->setBody(makeJson({{"error","name and email required"}}));
            return;
        }

        try {
            auto mysql = MySQLPool::instance().acquire();
            std::string sql = "INSERT INTO users (name, email) VALUES ('"
                              + mysql->escape(name) + "','"
                              + mysql->escape(email) + "')";
            mysql->execute(sql);
            uint64_t newId = mysql->lastInsertId();

            resp->setStatusCode(HttpResponse::k200Ok);
            resp->setContentType("application/json; charset=utf-8");
            resp->setBody(makeJson({
                {"id",      std::to_string(newId)},
                {"name",    name},
                {"email",   email},
                {"message", "created"},
            }));
        } catch (const std::exception& e) {
            resp->setStatusCode(HttpResponse::k500InternalError);
            resp->setBody(makeJson({{"error", e.what()}}));
        }
    });

    // DELETE /api/users/:id → 删除用户（同时清 Redis 缓存）
    server.del("/api/users/:id", [](const HttpRequest&, HttpResponse* resp,
                                     const Router::Params& params) {
        std::string id = params.count("id") ? params.at("id") : "";
        try {
            auto mysql = MySQLPool::instance().acquire();
            int n = mysql->execute("DELETE FROM users WHERE id=" + mysql->escape(id));
            if (n == 0) {
                resp->setStatusCode(HttpResponse::k404NotFound);
                resp->setBody(makeJson({{"error","user not found"}}));
                return;
            }

            // 清除 Redis 缓存
            auto redis = RedisPool::instance().acquire();
            redis->del("user:" + id);

            resp->setStatusCode(HttpResponse::k200Ok);
            resp->setContentType("application/json");
            resp->setBody(makeJson({{"message","deleted"},{"id",id}}));
        } catch (const std::exception& e) {
            resp->setStatusCode(HttpResponse::k500InternalError);
            resp->setBody(makeJson({{"error", e.what()}}));
        }
    });

    // ── Redis 直接操作路由 ────────────────────────────────────────

    // GET /api/cache/:key → 读取 Redis key
    server.get("/api/cache/:key", [](const HttpRequest&, HttpResponse* resp,
                                      const Router::Params& params) {
        std::string key = params.count("key") ? params.at("key") : "";
        try {
            auto redis = RedisPool::instance().acquire();
            auto val   = redis->get(key);
            long long remain = redis->ttl(key);

            if (!val) {
                resp->setStatusCode(HttpResponse::k404NotFound);
                resp->setBody(makeJson({{"error","key not found"}}));
                return;
            }
            resp->setStatusCode(HttpResponse::k200Ok);
            resp->setContentType("application/json; charset=utf-8");
            resp->setBody(makeJson({
                {"key",   key},
                {"value", *val},
                {"ttl",   std::to_string(remain)},
            }));
        } catch (const std::exception& e) {
            resp->setStatusCode(HttpResponse::k500InternalError);
            resp->setBody(makeJson({{"error", e.what()}}));
        }
    });

    // POST /api/cache/:key → 写入 Redis key（body=value，?ttl=60）
    server.post("/api/cache/:key", [](const HttpRequest& req, HttpResponse* resp,
                                       const Router::Params& params) {
        std::string key   = params.count("key") ? params.at("key") : "";
        std::string value = req.body();

        // 从 query 解析 ttl
        int ttl = 300;
        auto q = req.query();
        auto pos = q.find("ttl=");
        if (pos != std::string::npos) {
            try { ttl = std::stoi(q.substr(pos + 4)); } catch (...) {}
        }

        try {
            auto redis = RedisPool::instance().acquire();
            redis->set(key, value, ttl);
            resp->setStatusCode(HttpResponse::k200Ok);
            resp->setContentType("application/json");
            resp->setBody(makeJson({{"key",key},{"ttl",std::to_string(ttl)},{"status","ok"}}));
        } catch (const std::exception& e) {
            resp->setStatusCode(HttpResponse::k500InternalError);
            resp->setBody(makeJson({{"error", e.what()}}));
        }
    });

    // DELETE /api/cache/:key → 删除 Redis key
    server.del("/api/cache/:key", [](const HttpRequest&, HttpResponse* resp,
                                      const Router::Params& params) {
        std::string key = params.count("key") ? params.at("key") : "";
        try {
            auto redis = RedisPool::instance().acquire();
            bool ok    = redis->del(key);
            resp->setStatusCode(HttpResponse::k200Ok);
            resp->setContentType("application/json");
            resp->setBody(makeJson({{"key",key},{"deleted",ok?"true":"false"}}));
        } catch (const std::exception& e) {
            resp->setStatusCode(HttpResponse::k500InternalError);
            resp->setBody(makeJson({{"error", e.what()}}));
        }
    });

    // GET /api/stats → 服务器 + 连接池状态
    server.get("/api/stats", [](const HttpRequest&, HttpResponse* resp,
                                 const Router::Params&) {
        resp->setStatusCode(HttpResponse::k200Ok);
        resp->setContentType("application/json; charset=utf-8");
        resp->setBody(makeJson({
            {"server",         "HighPerf WebServer"},
            {"mysql_idle",     std::to_string(MySQLPool::instance().idleCount())},
            {"redis_idle",     std::to_string(RedisPool::instance().idleCount())},
            {"mysql_pool",     std::to_string(MySQLPool::instance().poolSize())},
        }));
    });
}

// ── main ─────────────────────────────────────────────────────────
int main(int argc, char* argv[]) {
    // 默认配置
    std::string ip      = "";               //监听所有网卡
    uint16_t    port    = 8080;             //监听端口
    int         threads = 0;                //IO线程数
    std::string docRoot = "./resources";    //静态文件根目录

    // MySQL 配置
    MySQLConfig mysqlCfg;               //MySQL配置对象
    mysqlCfg.host     = "127.0.0.1";    //MySQL主机地址
    mysqlCfg.port     = 3306;           //MySQL端口
    mysqlCfg.user     = "root";         //MySQL用户名
    mysqlCfg.password = "123456";       //MySQL密码
    mysqlCfg.dbname   = "webserver";    //MySQL数据库名称
    mysqlCfg.poolSize = 10;             //MySQL连接池大小

    // Redis 
    RedisConfig redisCfg;
    redisCfg.host     = "127.0.0.1";    //Redis主机地址
    redisCfg.port     = 6379;           //Redis端口
    redisCfg.password = "";             //Redis密码
    redisCfg.poolSize = 8;              //Redis连接池大小

    // 解析命令行参数
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if      (arg == "-p" && i+1 < argc) port              = (uint16_t)std::stoi(argv[++i]);     //监听端口
        else if (arg == "-t" && i+1 < argc) threads           = std::stoi(argv[++i]);               //IO线程数
        else if (arg == "-d" && i+1 < argc) docRoot           = argv[++i];                          //静态文件根目录
        else if (arg == "--mysql-host" && i+1 < argc) mysqlCfg.host     = argv[++i];                //MySQL主机地址    
        else if (arg == "--mysql-port" && i+1 < argc) mysqlCfg.port     = std::stoi(argv[++i]);     //MySQL端口
        else if (arg == "--mysql-user" && i+1 < argc) mysqlCfg.user     = argv[++i];                //MySQL用户名
        else if (arg == "--mysql-pass" && i+1 < argc) mysqlCfg.password = argv[++i];                //MySQL密码
        else if (arg == "--mysql-db"   && i+1 < argc) mysqlCfg.dbname   = argv[++i];                //MySQL数据库名称
        else if (arg == "--redis-host" && i+1 < argc) redisCfg.host     = argv[++i];                //Redis主机地址
        else if (arg == "--redis-port" && i+1 < argc) redisCfg.port     = std::stoi(argv[++i]);     //Redis端口
        else if (arg == "--redis-pass" && i+1 < argc) redisCfg.password = argv[++i];                //Redis密码
        else if (arg == "-h") {                                                     //帮助信息
            std::cout <<
                "用法: webserver [选项]\n"
                "  -p PORT           监听端口 (默认 8080)\n"
                "  -t N              IO线程数 (默认 CPU核数)\n"
                "  -d DIR            静态文件根目录 (默认 ./resources)\n"
                "  --mysql-host H    MySQL 主机 (默认 127.0.0.1)\n"
                "  --mysql-port P    MySQL 端口 (默认 3306)\n"
                "  --mysql-user U    MySQL 用户名 (默认 root)\n"
                "  --mysql-pass P    MySQL 密码\n"
                "  --mysql-db D      MySQL 数据库名 (默认 webserver)\n"
                "  --redis-host H    Redis 主机 (默认 127.0.0.1)\n"
                "  --redis-port P    Redis 端口 (默认 6379)\n"
                "  --redis-pass P    Redis 密码\n";
            return 0;
        }
    }

    ::signal(SIGPIPE, SIG_IGN);         //忽略SIGPIPE信号
    ::signal(SIGINT,  signalHandler);   //处理SIGINT信号
    ::signal(SIGTERM, signalHandler);   //处理SIGTERM信号

    // ── 初始化连接池 ────────────────────────────────────────────
    std::cout << "[MySQL] 初始化连接池 " << mysqlCfg.host << ":"    //MySQL主机地址
              << mysqlCfg.port << "/" << mysqlCfg.dbname << "\n";   //MySQL数据库名称
    try {
        MySQLPool::instance().init(mysqlCfg);                     //初始化MySQL连接池
        std::cout << "[MySQL] 连接池就绪，大小=" << mysqlCfg.poolSize << "\n"; //MySQL连接池大小
    } catch (const std::exception& e) {
        std::cerr << "[MySQL] 初始化失败: " << e.what()              //MySQL初始化失败原因
                  << "（API路由将不可用，静态文件仍可服务）\n";
    }

    std::cout << "[Redis] 初始化连接池 " << redisCfg.host << ":"    //Redis主机地址
              << redisCfg.port << "\n";                             //Redis端口
    try {
        RedisPool::instance().init(redisCfg);                     //初始化Redis连接池
        std::cout << "[Redis] 连接池就绪，大小=" << redisCfg.poolSize << "\n"; //Redis连接池大小
    } catch (const std::exception& e) {
        std::cerr << "[Redis] 初始化失败: " << e.what()              //Redis初始化失败原因
                  << "（缓存功能将不可用）\n";
    }

    // ── 启动服务器 ───────────────────────────────────────────────
    int numThreads = threads > 0 ? threads                           //IO线程数
                                 : (int)std::thread::hardware_concurrency(); //CPU核数

    EventLoop loop;                                          //事件循环
    g_loop = &loop;                                          //全局事件循环指针

    HttpServer server(&loop, ip, port, docRoot, numThreads);  //创建HTTP服务器
    registerRoutes(server);                                    //注册路由

    std::cout << "\n╔══════════════════════════════════════════╗\n"
              << "║       高性能 WEB 服务器 已启动            ║\n"
              << "╠══════════════════════════════════════════╣\n"
              << "║  监听端口:   " << port     << "\n"
              << "║  IO 线程:    " << numThreads << "\n"
              << "║  静态目录:   " << docRoot  << "\n"
              << "║  MySQL:      " << mysqlCfg.host << ":" << mysqlCfg.port << "\n"
              << "║  Redis:      " << redisCfg.host << ":" << redisCfg.port << "\n"
              << "╠══════════════════════════════════════════╣\n"
              << "║  API 路由：                              ║\n"
              << "║   GET  /api/ping                         ║\n"
              << "║   GET  /api/stats                        ║\n"
              << "║   GET  /api/users                        ║\n"
              << "║   GET  /api/users/:id   (Redis缓存)      ║\n"
              << "║   POST /api/users                        ║\n"
              << "║   DEL  /api/users/:id   (清Redis缓存)    ║\n"
              << "║   GET  /api/cache/:key                   ║\n"
              << "║   POST /api/cache/:key                   ║\n"
              << "║   DEL  /api/cache/:key                   ║\n"
              << "╚══════════════════════════════════════════╝\n\n";

    server.start();                                        //启动HTTP服务器
    loop.loop();                                         //启动事件循环

    // ── 清理 ────────────────────────────────────────────────────
    MySQLPool::instance().shutdown();                       //关闭MySQL连接池
    RedisPool::instance().shutdown();                       //关闭Redis连接池

    std::cout << "[WebServer] 已停止\n";                      //Web服务器已停止
    return 0;
}
