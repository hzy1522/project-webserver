#pragma once
#include <string>
#include <cctype>
#include <sstream>
#include <iomanip>

// URL 编解码器：支持中文（UTF-8 百分号编码）
class UrlCodec {
public:
    // URL 解码：%XX 转义 -> 原始字节（UTF-8 中文还原）
    static std::string decode(const std::string& src) {
        std::string result;
        result.reserve(src.size());
        for (size_t i = 0; i < src.size(); ++i) {
            if (src[i] == '+') {
                result += ' ';
            } else if (src[i] == '%' && i + 2 < src.size() &&
                       isxdigit(static_cast<unsigned char>(src[i+1])) &&
                       isxdigit(static_cast<unsigned char>(src[i+2]))) {
                int hi = hexVal(src[i+1]);
                int lo = hexVal(src[i+2]);
                result += static_cast<char>((hi << 4) | lo);
                i += 2;
            } else {
                result += src[i];
            }
        }
        return result;
    }

    // URL 编码：非字母数字字符 -> %XX
    static std::string encode(const std::string& src) {
        std::ostringstream oss;
        oss << std::hex << std::uppercase;
        for (unsigned char c : src) {
            if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
                oss << c;
            } else if (c == ' ') {
                oss << '+';
            } else {
                oss << '%' << std::setw(2) << std::setfill('0') << static_cast<int>(c);
            }
        }
        return oss.str();
    }

    // 去除路径中的 ".." 防止目录穿越
    static std::string sanitizePath(const std::string& path) {
        std::string result;
        result.reserve(path.size());
        for (size_t i = 0; i < path.size(); ++i) {
            if (path[i] == '.' && i + 1 < path.size() && path[i+1] == '.') {
                // 跳过 ..
                ++i;
                continue;
            }
            result += path[i];
        }
        // 规范化多余的斜杠
        std::string final_result;
        bool lastSlash = false;
        for (char c : result) {
            if (c == '/') {
                if (!lastSlash) final_result += c;
                lastSlash = true;
            } else {
                final_result += c;
                lastSlash = false;
            }
        }
        return final_result;
    }

private:
    static int hexVal(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return 0;
    }
};
