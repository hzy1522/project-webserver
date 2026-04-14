cmake_minimum_required(VERSION 3.10)
project(WebServer CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_BUILD_TYPE Release)
set(CMAKE_CXX_FLAGS_RELEASE "-O2")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra -pthread")

include_directories(src)

# ── 查找 MySQL 客户端库 ─────────────────────────────────────────
find_path(MYSQL_INCLUDE_DIR NAMES mysql/mysql.h
    PATHS /usr/include /usr/local/include /usr/include/mysql)
find_library(MYSQL_LIBRARY NAMES mysqlclient
    PATHS /usr/lib /usr/local/lib /usr/lib/x86_64-linux-gnu
          /usr/lib/aarch64-linux-gnu)

if(NOT MYSQL_INCLUDE_DIR OR NOT MYSQL_LIBRARY)
    message(FATAL_ERROR
        "未找到 MySQL 客户端库！请安装：\n"
        "  Ubuntu/Debian: sudo apt install libmysqlclient-dev\n"
        "  CentOS/RHEL:   sudo yum install mysql-devel\n"
        "找到的头文件路径: ${MYSQL_INCLUDE_DIR}\n"
        "找到的库路径:     ${MYSQL_LIBRARY}")
endif()

message(STATUS "MySQL include: ${MYSQL_INCLUDE_DIR}")
message(STATUS "MySQL library: ${MYSQL_LIBRARY}")
include_directories(${MYSQL_INCLUDE_DIR})

# ── 查找 hiredis（Redis C 客户端）───────────────────────────────
find_path(HIREDIS_INCLUDE_DIR NAMES hiredis/hiredis.h
    PATHS /usr/include /usr/local/include)
find_library(HIREDIS_LIBRARY NAMES hiredis
    PATHS /usr/lib /usr/local/lib /usr/lib/x86_64-linux-gnu
          /usr/lib/aarch64-linux-gnu)

if(NOT HIREDIS_INCLUDE_DIR OR NOT HIREDIS_LIBRARY)
    message(FATAL_ERROR
        "未找到 hiredis 库！请安装：\n"
        "  Ubuntu/Debian: sudo apt install libhiredis-dev\n"
        "  CentOS/RHEL:   sudo yum install hiredis-devel")
endif()

message(STATUS "hiredis include: ${HIREDIS_INCLUDE_DIR}")
message(STATUS "hiredis library: ${HIREDIS_LIBRARY}")
include_directories(${HIREDIS_INCLUDE_DIR})

# ── 收集源文件 ──────────────────────────────────────────────────
file(GLOB_RECURSE SOURCES
    "src/base/*.cpp"
    "src/net/*.cpp"
    "src/http/*.cpp"
    "src/timer/*.cpp"
    "src/db/*.cpp"
    "src/main.cpp"
)

add_executable(webserver ${SOURCES})

target_link_libraries(webserver
    pthread
    ${MYSQL_LIBRARY}
    ${HIREDIS_LIBRARY}
)

# ── 拷贝资源目录和 SQL 初始化文件 ──────────────────────────────
file(COPY ${CMAKE_SOURCE_DIR}/resources  DESTINATION ${CMAKE_BINARY_DIR})
file(COPY ${CMAKE_SOURCE_DIR}/sql        DESTINATION ${CMAKE_BINARY_DIR})
