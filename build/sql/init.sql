-- 高性能 WEB 服务器 数据库初始化脚本
-- 执行：mysql -u root -p < sql/init.sql

CREATE DATABASE IF NOT EXISTS webserver
    CHARACTER SET utf8mb4
    COLLATE utf8mb4_unicode_ci;

USE webserver;

-- ── 用户表 ──────────────────────────────────────────────────────
DROP TABLE IF EXISTS users;
CREATE TABLE users (
    id         BIGINT UNSIGNED  NOT NULL AUTO_INCREMENT,
    name       VARCHAR(64)      NOT NULL COMMENT '用户名',
    email      VARCHAR(128)     NOT NULL COMMENT '邮箱',
    password   VARCHAR(256)     NOT NULL DEFAULT '' COMMENT '密码hash（预留）',
    created_at DATETIME         NOT NULL DEFAULT CURRENT_TIMESTAMP,
    updated_at DATETIME         NOT NULL DEFAULT CURRENT_TIMESTAMP
                                ON UPDATE CURRENT_TIMESTAMP,
    PRIMARY KEY (id),
    UNIQUE KEY  uk_email (email)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='用户表';

-- 插入测试数据
INSERT INTO users (name, email) VALUES
    ('张三',   'zhangsan@example.com'),
    ('李四',   'lisi@example.com'),
    ('王五',   'wangwu@example.com'),
    ('Alice',  'alice@example.com'),
    ('Bob',    'bob@example.com');

-- ── 文章表（扩展示例）────────────────────────────────────────────
DROP TABLE IF EXISTS articles;
CREATE TABLE articles (
    id         BIGINT UNSIGNED  NOT NULL AUTO_INCREMENT,
    user_id    BIGINT UNSIGNED  NOT NULL COMMENT '作者ID',
    title      VARCHAR(256)     NOT NULL COMMENT '标题',
    content    TEXT             NOT NULL COMMENT '正文',
    views      INT UNSIGNED     NOT NULL DEFAULT 0 COMMENT '浏览次数',
    created_at DATETIME         NOT NULL DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (id),
    KEY idx_user_id (user_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='文章表';

INSERT INTO articles (user_id, title, content) VALUES
    (1, 'C++ 高性能服务器', 'Reactor 模型是高性能服务器的核心...'),
    (1, 'Redis 缓存最佳实践', '合理设置 TTL，避免缓存雪崩...'),
    (2, 'MySQL 索引优化', '使用 EXPLAIN 分析查询计划...'),
    (3, '时间轮算法详解', 'O(1) 时间复杂度的定时器实现...'),
    (4, 'epoll ET vs LT', '边缘触发需要循环读完所有数据...');

-- ── 会话表（Redis 存储更合适，这里仅作为 DB 备份）──────────────
DROP TABLE IF EXISTS sessions;
CREATE TABLE sessions (
    session_id VARCHAR(64)  NOT NULL,
    user_id    BIGINT UNSIGNED NOT NULL,
    data       TEXT,
    expires_at DATETIME     NOT NULL,
    PRIMARY KEY (session_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='会话表';

SELECT '数据库初始化完成！' AS message;
SELECT COUNT(*) AS user_count FROM users;
SELECT COUNT(*) AS article_count FROM articles;
