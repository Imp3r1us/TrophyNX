// See store_file.h.
#include "store_file.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

namespace {

// Reads one character at a time through a 4 KB buffer.
struct Reader {
    FILE* f;
    char buf[4096];
    size_t len = 0, pos = 0;
    explicit Reader(FILE* file) : f(file) {}
    int get() {
        if (pos == len) {
            len = fread(buf, 1, sizeof(buf), f);
            pos = 0;
            if (!len) return -1;
        }
        return (unsigned char)buf[pos++];
    }
    int peekSkipSpace() {
        int c;
        while ((c = get()) == ' ' || c == '\n' || c == '\r' || c == '\t') {}
        return c;
    }
};

bool readString(Reader& r, std::string& out) {   // after the opening quote
    out.clear();
    for (int c; (c = r.get()) >= 0;) {
        if (c == '"') return true;
        if (c == '\\') {
            c = r.get();
            if (c < 0) return false;
            if (c == 'n') c = '\n'; else if (c == 't') c = '\t';
        }
        if (out.size() < 1024) out += (char)c;   // keys are short: a runaway string can't eat the heap
    }
    return false;
}

// Skips any JSON value whose first character is c. For a number, its text goes into num. Returns the character that
// follows the value (already read), or -2 on an error.
int skipValue(Reader& r, int c, std::string* num) {
    if (c == '"') {
        std::string s;
        return readString(r, s) ? r.peekSkipSpace() : -2;
    }
    if (c == '{' || c == '[') {
        int depth = 1;
        while (depth > 0) {
            c = r.get();
            if (c < 0) return -2;
            if (c == '"') { std::string s; if (!readString(r, s)) return -2; }
            else if (c == '{' || c == '[') depth++;
            else if (c == '}' || c == ']') depth--;
        }
        return r.peekSkipSpace();
    }
    std::string t;
    while (c >= 0 && c != ',' && c != '}' && c != ' ' && c != '\n' && c != '\r' && c != '\t') {
        if (t.size() < 64) t += (char)c;
        c = r.get();
    }
    if (num) *num = t;
    if (c == ' ' || c == '\n' || c == '\r' || c == '\t') c = r.peekSkipSpace();
    return t.empty() ? -2 : c;
}

bool isNumber(const std::string& t) {
    if (t.empty()) return false;
    char* end = nullptr;
    strtod(t.c_str(), &end);
    return end && *end == 0 && (t[0] == '-' || (t[0] >= '0' && t[0] <= '9'));
}

// Every "key": number pair in file order. False if the file is not a JSON object.
bool scanFile(FILE* f, const std::function<void(const std::string&, uint64_t)>& fn) {
    Reader r(f);
    if (r.peekSkipSpace() != '{') return false;
    int c = r.peekSkipSpace();
    if (c == '}') return true;
    std::string key, num;
    while (true) {
        if (c != '"' || !readString(r, key)) return false;
        if (r.peekSkipSpace() != ':') return false;
        num.clear();
        c = skipValue(r, r.peekSkipSpace(), &num);
        if (c == -2) return false;
        if (isNumber(num)) fn(key, (uint64_t)strtod(num.c_str(), nullptr));
        if (c == '}') return true;
        if (c != ',') return false;
        c = r.peekSkipSpace();
    }
}

void writeEntry(FILE* out, bool& first, const std::string& key, uint64_t v) {
    fprintf(out, "%s  \"%s\": %llu", first ? "" : ",\n", key.c_str(), (unsigned long long)v);
    first = false;
}

}  // namespace

bool storeScan(const std::string& path, const std::string& prefix, const std::function<void(const std::string&, uint64_t)>& fn) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    bool ok = scanFile(f, [&](const std::string& k, uint64_t v) {
        if (prefix.empty() || k.compare(0, prefix.size(), prefix) == 0) fn(k, v);
    });
    fclose(f);
    return ok;
}

int storeMerge(const std::string& path, const std::map<std::string, uint64_t>& add) {
    const std::string tmp = path + ".tmp";
    FILE* in = fopen(path.c_str(), "rb");
    FILE* out = fopen(tmp.c_str(), "wb");
    if (!out) { if (in) fclose(in); return -1; }
    fputs("{\n", out);
    bool first = true;
    int added = 0;
    auto next = add.begin();   // new keys go in before the first existing key that sorts after them
    std::map<std::string, uint64_t> seen;   // keys of `add` that the file already has
    auto flushBefore = [&](const std::string* key) {
        for (; next != add.end() && (!key || next->first < *key); ++next) {
            if (seen.count(next->first)) continue;
            writeEntry(out, first, next->first, next->second);
            added++;
        }
    };
    bool parsed = true;
    if (in) {
        // pass 1: which new keys are already in the file (anywhere: it may not be sorted)
        parsed = scanFile(in, [&](const std::string& k, uint64_t v) { if (add.count(k)) seen[k] = v; });
        if (parsed) {
            rewind(in);
            scanFile(in, [&](const std::string& k, uint64_t v) {
                flushBefore(&k);
                writeEntry(out, first, k, v);
            });
        }
        fclose(in);
    }
    flushBefore(nullptr);
    fputs(first ? "}\n" : "\n}\n", out);
    bool ok = fclose(out) == 0;
    if (!ok) { remove(tmp.c_str()); return -1; }
    if (in && !parsed) {   // unreadable: keep it aside rather than lose it silently
        std::string bad = path + ".bad";
        remove(bad.c_str());
        rename(path.c_str(), bad.c_str());
    } else remove(path.c_str());
    if (rename(tmp.c_str(), path.c_str()) != 0) return -1;
    return added;
}
