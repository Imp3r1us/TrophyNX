#include "i18n.h"
#include "platform.h"
#include "cJSON.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <unordered_map>
#ifdef __SWITCH__
#include <switch.h>
#endif

namespace i18n {

typedef std::unordered_map<std::string, std::string> Table;

namespace {
std::string g_dir, g_userDir, g_bundle, g_cur = "en";
bool g_haveBundle = false;
// Tables are never freed: tr() hands out pointers into them and a language switch happens a few times per session.
std::deque<std::unique_ptr<Table>> g_tables;
const Table* g_en = nullptr;
const Table* g_lang = nullptr;
Table g_gameTexts;                 // "<TITLEID>.<id>.name|desc" of the games read so far, in the current language
std::vector<std::string> g_gameLoaded;   // title ids already read (found or not)
bool g_pluralZero = false;   // 0 takes the singular (French, Portuguese)
bool g_pluralSlavic = false; // 1, 21, 31... / 2-4, 22-24... / the rest (Russian, Ukrainian)

bool readText(const std::string& path, std::string& out) {
    std::vector<uint8_t> b;
    if (!readFile(path, b)) return false;
    out.assign(b.begin(), b.end());
    return true;
}

bool validCode(const std::string& code) {
    if (code.empty() || code.size() > 16) return false;
    for (char c : code)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    return true;
}

// JSON text of the language file `code` (SD card first, then the built-in one).
bool fileText(const std::string& code, std::string& out) {
    if (!validCode(code)) return false;
    if (!g_userDir.empty() && readText(g_userDir + "/" + code + ".json", out)) return true;
    if (g_haveBundle) {
        cJSON* root = cJSON_Parse(g_bundle.c_str());
        if (!root) return false;
        cJSON* o = cJSON_GetObjectItemCaseSensitive(root, code.c_str());
        char* txt = o ? cJSON_PrintUnformatted(o) : nullptr;
        if (txt) { out = txt; free(txt); }
        cJSON_Delete(root);
        return txt != nullptr;
    }
    return !g_dir.empty() && readText(g_dir + "/" + code + ".json", out);
}

const Table* build(const std::string& code) {
    std::string text;
    std::vector<std::pair<std::string, std::string>> kv;
    if (!fileText(code, text) || !parseFlat(text, kv)) return nullptr;
    g_tables.emplace_back(new Table());
    Table* t = g_tables.back().get();
    for (auto& e : kv) (*t)[e.first] = e.second;
    return t;
}

const char* lookup(const std::string& key) {
    if (g_lang) { auto it = g_lang->find(key); if (it != g_lang->end()) return it->second.c_str(); }
    if (g_en) { auto it = g_en->find(key); if (it != g_en->end()) return it->second.c_str(); }
    return nullptr;
}

std::string substitute(const std::string& s, Args args, const char* numName, const std::string& num) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '{') {
            size_t e = s.find('}', i);
            if (e != std::string::npos) {
                std::string n = s.substr(i + 1, e - i - 1);
                bool found = false;
                if (numName && n == numName) { out += num; found = true; }
                else for (const auto& a : args) if (n == a.first) { out += a.second; found = true; break; }
                if (found) { i = e; continue; }
            }
        }
        out += s[i];
    }
    return out;
}
}  // namespace

bool parseFlat(const std::string& json, std::vector<std::pair<std::string, std::string>>& out) {
    cJSON* root = cJSON_Parse(json.c_str());
    if (!root || !cJSON_IsObject(root)) { cJSON_Delete(root); return false; }
    for (cJSON* e = root->child; e; e = e->next)
        if (cJSON_IsString(e) && e->string) out.push_back({e->string, e->valuestring});
    cJSON_Delete(root);
    return true;
}

std::vector<std::string> placeholders(const std::string& text) {
    std::vector<std::string> r;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] != '{') continue;
        size_t e = text.find('}', i);
        if (e == std::string::npos) break;
        std::string n = text.substr(i + 1, e - i - 1);
        if (std::find(r.begin(), r.end(), n) == r.end()) r.push_back(n);
        i = e;
    }
    return r;
}

// Changing where the files are drops the loaded tables (the next load() reads them again).
static void sourcesChanged() { g_gameTexts.clear(); g_gameLoaded.clear(); g_en = nullptr; g_lang = nullptr; g_cur = "en"; g_pluralZero = g_pluralSlavic = false; }

void setBuiltinDir(const std::string& dir) { g_dir = dir; g_haveBundle = false; sourcesChanged(); }
void setBuiltinBundle(const char* json, size_t size) { g_bundle.assign(json, size); g_haveBundle = true; sourcesChanged(); }
void setUserDir(const std::string& dir) { g_userDir = dir; sourcesChanged(); }

const char* tr(const char* key) {
    const char* t = lookup(key);
    return t ? t : key;
}

const char* find(const char* key) { return lookup(key); }

std::string fmt(const char* key, Args args) { return substitute(tr(key), args, nullptr, ""); }

std::string plural(const char* key, long long n, Args args) {
    const std::string base = key;
    std::string k = base + (n == 1 || (g_pluralZero && n == 0) ? ".one" : ".other");
    const char* t = nullptr;
    if (g_pluralSlavic && n != 1) {   // the forms English doesn't have; without them, ".other"
        const long long d = n % 10, h = n % 100;
        if (d >= 2 && d <= 4 && (h < 12 || h > 14)) t = lookup(base + ".few");
        else if (d == 1 && h != 11) {   // 21 is written like 1, but a ".one" without the number ("yesterday") is for 1 only
            t = lookup(base + ".one21");
            if (!t && (t = lookup(base + ".one")) && !strstr(t, "{n}")) t = nullptr;
        }
    }
    if (!t) t = lookup(k);
    return substitute(t ? t : k.c_str(), args, "n", std::to_string(n));
}

// Reads <dir>/games/<code>/<TITLEID>.json: {"<achievement id>": {"name": "...", "desc": "..."}, ...}
static void loadGameFile(const std::string& dir, const std::string& code, const std::string& tid) {
    if (dir.empty()) return;
    std::string text;
    if (!readText(dir + "/games/" + code + "/" + tid + ".json", text)) return;
    cJSON* root = cJSON_Parse(text.c_str());
    if (!root || !cJSON_IsObject(root)) { cJSON_Delete(root); return; }
    for (cJSON* a = root->child; a; a = a->next) {
        if (!a->string || !cJSON_IsObject(a)) continue;
        for (const char* f : {"name", "desc"}) {
            cJSON* v = cJSON_GetObjectItemCaseSensitive(a, f);
            if (cJSON_IsString(v) && v->valuestring[0]) g_gameTexts[tid + "." + a->string + "." + f] = v->valuestring;
        }
    }
    cJSON_Delete(root);
}

const char* gameText(const std::string& titleId, const std::string& achId, bool desc) {
    if (g_cur == "en" || !validCode(g_cur)) return nullptr;
    const std::string key = titleId + "." + achId + (desc ? ".desc" : ".name");
    if (!g_haveBundle && std::find(g_gameLoaded.begin(), g_gameLoaded.end(), titleId) == g_gameLoaded.end()) {
        g_gameLoaded.push_back(titleId);
        loadGameFile(g_dir, g_cur, titleId);       // built-in first, the SD card's file overrides it key by key
        loadGameFile(g_userDir, g_cur, titleId);
    }
    auto it = g_gameTexts.find(key);
    if (it != g_gameTexts.end()) return it->second.c_str();
    return lookup("g." + key);   // the live module: packed into the bundle
}

void downloadedTexts(const std::string& titleId, const std::function<void(const std::string&, const std::string&, const std::string&)>& each) {
    if (g_cur == "en" || g_userDir.empty() || !validCode(g_cur)) return;
    FILE* f = fopen((g_userDir + "/steam/" + g_cur + "/" + titleId + ".txt").c_str(), "rb");
    if (!f) return;
    char buf[512];
    std::string line;
    while (fgets(buf, sizeof(buf), f)) {
        line += buf;
        if (line.back() != '\n') continue;   // a longer line, or the file was cut there: only whole lines count
        line.pop_back();
        const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (line[0] != '#' && b != std::string::npos && a > 0 && b > a + 1) each(line.substr(0, a), line.substr(a + 1, b - a - 1), line.substr(b + 1));
        line.clear();
    }
    fclose(f);
}

std::string systemLanguage() {
#ifdef __SWITCH__
    std::string code = "en";
    if (R_SUCCEEDED(setInitialize())) {
        u64 raw = 0;
        SetLanguage lang;
        if (R_SUCCEEDED(setGetSystemLanguage(&raw)) && R_SUCCEEDED(setMakeLanguage(raw, &lang))) {
            switch (lang) {
                case SetLanguage_FR: case SetLanguage_FRCA: code = "fr"; break;
                case SetLanguage_ES: case SetLanguage_ES419: code = "es"; break;
                case SetLanguage_PT: case SetLanguage_PTBR: code = "pt"; break;
                case SetLanguage_RU: code = "ru"; break;   // English until there is a ru.json (resolve)
                default: break;
            }
        }
        setExit();
    }
    return code;
#else
    return "en";
#endif
}

std::string resolve(const std::string& pref) {
    if (!pref.empty() && pref != "auto") return pref;
    std::string sys = systemLanguage(), text;
    return fileText(sys, text) ? sys : "en";
}

bool load(const std::string& code) {
    if (!g_en) g_en = build("en");
    const Table* t = code == "en" ? nullptr : build(code);
    g_lang = t;
    g_gameTexts.clear();
    g_gameLoaded.clear();
    g_cur = (t || code == "en") ? code : "en";
    g_pluralZero = g_pluralSlavic = false;
    if (g_lang) {
        auto it = g_lang->find("lang.plural");
        const std::string rule = it == g_lang->end() ? "" : it->second;
        g_pluralZero = rule == "n01";
        g_pluralSlavic = rule == "slavic";
    }
    return t != nullptr || code == "en";
}

void select(const std::string& pref) {
    std::string c = resolve(pref);
    if (c == g_cur && g_en) return;
    load(c);
}

const std::string& current() { return g_cur; }

std::vector<LangInfo> available() {
    std::vector<std::string> codes = {"en"};
    auto add = [&](const std::string& c) { if (validCode(c) && std::find(codes.begin(), codes.end(), c) == codes.end()) codes.push_back(c); };
    auto scan = [&](const std::string& dir) {
        for (const std::string& f : listDir(dir)) {
            size_t n = f.size();
            if (n > 5 && f.compare(n - 5, 5, ".json") == 0) add(f.substr(0, n - 5));
        }
    };
    if (g_haveBundle) {
        cJSON* root = cJSON_Parse(g_bundle.c_str());
        if (root) {
            for (cJSON* e = root->child; e; e = e->next) if (e->string) add(e->string);
            cJSON_Delete(root);
        }
    } else if (!g_dir.empty()) scan(g_dir);
    if (!g_userDir.empty()) scan(g_userDir);
    std::sort(codes.begin() + 1, codes.end());
    std::vector<LangInfo> out;
    for (const std::string& c : codes) {
        std::string text;
        std::vector<std::pair<std::string, std::string>> kv;
        LangInfo li;
        li.code = c;
        li.name = c;
        if (fileText(c, text) && parseFlat(text, kv))
            for (auto& e : kv) if (e.first == "lang.name") li.name = e.second;
        out.push_back(li);
    }
    return out;
}

}  // namespace i18n
