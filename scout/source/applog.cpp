#include "applog.h"

#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <string>

namespace applog {

namespace {
std::string g_path;
}

void setPath(const char* path) {
    g_path = path ? path : "";
}

static std::string stampNow() {
    const std::time_t now = std::time(nullptr);
    char stamp[32] = "";
    if (const std::tm* t = std::localtime(&now)) std::strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", t);
    return stamp;
}

void writeLines(const char* prefix, const std::vector<std::string>& lines) {
    if (g_path.empty() || lines.empty()) return;
    FILE* fp = std::fopen(g_path.c_str(), "ab");
    if (!fp) return;
    const std::string stamp = stampNow();
    for (const auto& l : lines) std::fprintf(fp, "[%s] %s%s\n", stamp.c_str(), prefix, l.c_str());
    std::fclose(fp);
}

void write(const char* fmt, ...) {
    if (g_path.empty()) return;
    FILE* fp = std::fopen(g_path.c_str(), "ab");
    if (!fp) return;

    std::fprintf(fp, "[%s] ", stampNow().c_str());

    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(fp, fmt, ap);
    va_end(ap);
    std::fputc('\n', fp);
    std::fclose(fp);
}

} // namespace applog
