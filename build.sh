#!/bin/bash
# 高性能 WEB 服务器 构建脚本（Linux）
# 注意：本项目使用 Linux 特有 API（epoll、eventfd、timerfd、sendfile），
#       必须在 Linux 环境下编译和运行。可通过 Docker 或 Linux VM 构建。
set -e

BUILD_DIR="build"
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

echo -e "${GREEN}==> 检查系统依赖...${NC}"

# 检查必要工具
for cmd in cmake g++ make; do
    if ! command -v $cmd &>/dev/null; then
        echo -e "${RED}错误：未找到 $cmd${NC}"
        echo "    Linux: sudo apt install build-essential cmake"
        echo "    macOS: brew install cmake gcc make"
        exit 1
    fi
done
echo "  ✓ cmake / g++ / make"

# 检查 MySQL 客户端库
if ! dpkg -l | grep -q libmysqlclient-dev 2>/dev/null && \
   ! pkg-config --exists mysqlclient 2>/dev/null && \
   [ ! -f /usr/include/mysql/mysql.h ]; then
    echo -e "${YELLOW}警告：未检测到 libmysqlclient-dev${NC}"
    echo "    Linux: sudo apt install libmysqlclient-dev"
    BREW_PREFIX=`brew --prefix mysql-client 2>/dev/null` || BREW_PREFIX="/opt/homebrew/opt/mysql-client"
    echo "    macOS: brew install mysql-client && export PATH=\"${BREW_PREFIX}/bin:\$PATH\""
fi
echo "  ✓ MySQL 客户端库（请确认已安装）"

# 检查 hiredis
if ! dpkg -l | grep -q libhiredis-dev 2>/dev/null && \
   [ ! -f /usr/include/hiredis/hiredis.h ]; then
    echo -e "${YELLOW}警告：未检测到 libhiredis-dev${NC}"
    echo "    Linux: sudo apt install libhiredis-dev"
    echo "    macOS: brew install hiredis"
fi
echo "  ✓ hiredis（请确认已安装）"

echo ""
echo -e "${GREEN}==> 安装依赖命令:${NC}"
echo ""
echo "  Linux (Ubuntu/Debian):"
echo "    sudo apt install -y build-essential cmake \"
echo "        libmysqlclient-dev libhiredis-dev"
echo ""
echo "  macOS (Homebrew):"
echo "    brew install cmake mysql-client hiredis"
echo "    # Apple Silicon: export PATH=\"/opt/homebrew/opt/mysql-client/bin:\$PATH\""
echo ""

echo -e "${GREEN}==> 创建构建目录...${NC}"
mkdir -p "${BUILD_DIR}"
cd "${BUILD_DIR}"

echo -e "${GREEN}==> 运行 CMake...${NC}"
cmake .. -DCMAKE_BUILD_TYPE=Release

NPROC=`nproc 2>/dev/null` || NPROC=4
echo -e "${GREEN}==> 编译（使用 ${NPROC} 核心）...${NC}"
make -j${NPROC}

cd ..
echo ""
echo -e "${GREEN}✓ 构建完成！${NC}"
echo ""
echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
echo " 启动前准备："
echo ""
echo " 1. 初始化 MySQL 数据库："
echo "    mysql -u root -p < sql/init.sql"
echo ""
echo " 2. 确认 Redis 正在运行："
echo "    redis-cli ping  # 应返回 PONG"
echo ""
echo " 3. 启动服务器："
echo "    ./build/webserver \"
echo "        -p 8080 -t 4 \"
echo "        --mysql-pass '你的密码' \"
echo "        --mysql-db webserver"
echo ""
echo " 4. 测试 API："
echo "    curl http://localhost:8080/api/ping"
echo "    curl http://localhost:8080/api/users"
echo "    curl http://localhost:8080/api/users/1"
echo "    curl -X POST http://localhost:8080/api/users \"
echo "         -d 'name=新用户&email=new@example.com'"
echo "    curl http://localhost:8080/api/stats"
echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"