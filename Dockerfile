FROM ubuntu:22.04

RUN sed -i 's|http://archive.ubuntu.com/ubuntu|http://mirrors.aliyun.com/ubuntu|g' /etc/apt/sources.list && \
    apt-get update && apt-get install -y \
    build-essential cmake \
    libmysqlclient-dev libhiredis-dev default-libmysqlclient-dev \
    mysql-server redis-server \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
CMD ["bash"]
