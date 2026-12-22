#include "eventsfile.h"

#include "game_selector.h"

#include <cstdio>

namespace eventsfile {

namespace {

std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> out;
    for (size_t at = 0; at < text.size();) {
        size_t nl = text.find('\n', at);
        if (nl == std::string::npos) nl = text.size();
        out.push_back(trim(text.substr(at, nl - at)));
        at = nl + 1;
    }
    return out;
}

bool content(const std::string& line) { return !line.empty() && line[0] != '#'; }
bool isEvent(const std::string& line) { return content(line) && line.find('|') != std::string::npos; }
std::string idOf(const std::string& line) { return trim(line.substr(0, line.find('|'))); }

std::string join(const std::vector<std::string>& lines) {
    std::string out;
    bool any = false;
    for (const auto& l : lines) {
        out += l + "\n";
        any = any || content(l);
    }
    return any ? out : std::string();
}

// A field can't hold the separator or a line end.
std::string field(std::string s) {
    for (char& c : s) {
        if (c == '|' || c == '\n' || c == '\r') c = ' ';
    }
    return trim(s);
}

std::string path(const std::string& root, const std::string& tid) { return root + "/switch/TrophyScout/events/" + tid + ".txt"; }

} // namespace

bool recording(const std::string& text) {
    for (const auto& l : linesOf(text)) {
        if (content(l)) return l == "record";
    }
    return false;
}

std::vector<hook::EventSpec> events(const std::string& text) {
    std::string only, why;
    for (const auto& l : linesOf(text)) {
        if (isEvent(l)) only += l + "\n";
    }
    std::vector<hook::EventSpec> out;
    hook::parseEvents(only, out, why);
    return out;
}

std::string setRecording(const std::string& text, bool on) {
    std::vector<std::string> out;
    if (on) out.push_back("record");
    for (const auto& l : linesOf(text)) {
        if (l != "record") out.push_back(l);
    }
    return join(out);
}

std::string setEvent(const std::string& text, const hook::EventSpec& e) {
    hook::EventSpec now = e;
    now.function = field(e.function);
    {   // the address its note carries
        std::vector<hook::EventSpec> o;
        std::string why;
        if (hook::parseEvents("x | " + now.function + " | " + field(e.note), o, why) && !o.empty()) now = o[0];
    }
    // A function takes one hook, so it unlocks one achievement: another line with the same function goes.
    std::vector<std::string> out;
    for (const auto& l : linesOf(text)) {
        std::vector<hook::EventSpec> o;
        std::string why;
        const bool other = isEvent(l) && idOf(l) != field(e.id) && hook::parseEvents(l, o, why) && !o.empty();
        const bool located = other && o[0].recorded_at && now.recorded_at && o[0].recorded_build == now.recorded_build;
        if (other && (located ? o[0].recorded_at == now.recorded_at : o[0].function == now.function)) continue;
        out.push_back(l);
    }
    const std::string id = field(e.id), line = id + " | " + field(e.function) + (e.note.empty() ? "" : " | " + field(e.note));
    for (auto& l : out) {
        if (isEvent(l) && idOf(l) == id) {
            l = line;
            return join(out);
        }
    }
    out.push_back(line);
    return join(out);
}

std::string removeEvent(const std::string& text, const std::string& id) {
    std::vector<std::string> out;
    for (const auto& l : linesOf(text)) {
        if (!isEvent(l) || idOf(l) != field(id)) out.push_back(l);
    }
    return join(out);
}

std::string load(const std::string& root, const std::string& tid) {
    std::string s;
    if (FILE* fp = std::fopen(path(root, tid).c_str(), "rb")) {
        char b[4096];
        for (size_t n; (n = std::fread(b, 1, sizeof(b), fp)) > 0;) s.append(b, n);
        std::fclose(fp);
    }
    return s;
}

bool save(const std::string& root, const std::string& tid, const std::string& text, std::string& why) {
    const std::string p = path(root, tid);
    if (text.empty()) {
        std::remove(p.c_str());
        if (!selector::fileExists(p)) return true;
        why = "can't delete " + p;
        return false;
    }
    selector::ensureDirectoryRecursive(root + "/switch/TrophyScout/events");
    FILE* fp = std::fopen(p.c_str(), "wb");
    bool ok = fp && std::fwrite(text.data(), 1, text.size(), fp) == text.size();
    if (fp && std::fclose(fp) != 0) ok = false;
    if (!ok) why = "can't write " + p;
    return ok;
}

} // namespace eventsfile
