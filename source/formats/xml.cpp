// TrophyNX save readers: XML saves.
// Public API: include/save_formats.h. Helpers shared by the readers: internal.h.
#include "internal.h"

using namespace savefmt;

// ================================================================== XML saves ("xml" reader)
// Mirror of parseXml in tools/savelab/formats.js (same tree, see include/save_formats.h).
namespace {
struct XmlParser {
    const char* p;
    const char* end;
    std::string err;
    int depth = 0;
    size_t nodes = 0;

    bool fail(const char* m) { if (err.empty()) err = m; return false; }
    void ws() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++; }
    static bool nameChar(char c) { return isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.' || c == ':'; }
    static void utf8(std::string& o, unsigned cp) {
        if (cp < 0x80) o += (char)cp;
        else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 63)); }
        else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 63)); o += (char)(0x80 | (cp & 63)); }
        else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 63)); o += (char)(0x80 | ((cp >> 6) & 63)); o += (char)(0x80 | (cp & 63)); }
    }
    static std::string unescape(const char* a, const char* b) {
        std::string o;
        for (const char* q = a; q < b;) {
            if (*q != '&') { o += *q++; continue; }
            const char* semi = (const char*)memchr(q, ';', (size_t)(b - q));
            if (!semi || semi - q > 10) { o += *q++; continue; }
            std::string e(q + 1, semi);
            if (e == "lt") o += '<'; else if (e == "gt") o += '>'; else if (e == "amp") o += '&'; else if (e == "quot") o += '"'; else if (e == "apos") o += '\'';
            else if (e.size() > 1 && e[0] == '#') {
                unsigned cp = (e[1] == 'x' || e[1] == 'X') ? (unsigned)strtoul(e.c_str() + 2, nullptr, 16) : (unsigned)strtoul(e.c_str() + 1, nullptr, 10);
                if (cp) utf8(o, cp);
            } else { o.append(q, semi + 1); }
            q = semi + 1;
        }
        return o;
    }
    // "true" / "false" becomes a boolean, a whole-string number ("200", "-3.5", "1e3") a number, anything else stays text.
    static cJSON* value(const std::string& s) {
        if (s == "true" || s == "false") return cJSON_CreateBool(s == "true");
        if (!s.empty() && s.size() < 24) {
            char* e = nullptr;
            const char* c = s.c_str();
            bool numeric = (isdigit((unsigned char)c[0]) || ((c[0] == '-' || c[0] == '.') && s.size() > 1)) && !(c[0] == '0' && s.size() > 1 && isdigit((unsigned char)c[1]));
            for (char ch : s) if (!(isdigit((unsigned char)ch) || ch == '-' || ch == '+' || ch == '.' || ch == 'e' || ch == 'E')) numeric = false;   // no hex / inf / nan
            if (numeric) {
                double d = strtod(c, &e);
                if (e && !*e && std::isfinite(d)) return cJSON_CreateNumber(d);
            }
        }
        return cJSON_CreateString(s.c_str());
    }
    // Pruned build (live module): `trie` set = only the values the rule paths reach are built, the others are read and
    // dropped. Without a trie every place is "full": the whole tree, as before.
    const PathTrie* trie = nullptr;
    size_t memBudget = 0, used = 0;
    static PathSet fullSet() { PathSet q; q.full = true; return q; }
    PathSet kid(const PathSet& ps, const std::string& key) const { return trie ? childOf(*trie, ps, key) : fullSet(); }
    PathSet elem(const PathSet& ps, long i) const { return trie ? elemOf(*trie, ps, i) : fullSet(); }
    bool keeps(const PathSet& ps, long i) const { return trie && keepsPlace(*trie, ps, i); }
    bool charge(size_t n) {
        if (!memBudget) return true;
        used += n + sizeof(cJSON) + 48;
        if (used > memBudget) { fail("not enough memory"); return false; }
        return true;
    }
    bool readName(std::string& tag) {
        const char* a = p;
        while (p < end && nameChar(*p)) p++;
        if (p == a) { fail("XML: tag name expected"); return false; }
        tag.assign(a, p);
        return true;
    }
    // After "<" and the tag name: attributes, then "/>" or ">" content "</name>". *out: the element's object, or
    // nullptr when `ps` is dead (it is read and dropped). false: syntax error / no memory.
    bool element(const std::string& tag, const PathSet& ps, cJSON** out) {
        *out = nullptr;
        if (++depth > 200 || ++nodes > 2000000) { fail("XML too deep or too large"); return false; }
        const bool dead = ps.dead();
        cJSON* obj = nullptr;
        if (!dead) { if (!charge(tag.size())) return false; obj = cJSON_CreateObject(); }
        auto bail = [&]() { if (obj) cJSON_Delete(obj); return false; };
        for (;;) {
            ws();
            if (p >= end) { fail("XML: unterminated tag"); return bail(); }
            if (*p == '/') {
                if (p + 1 < end && p[1] == '>') { p += 2; depth--; *out = obj; return true; }
                fail("XML: stray /"); return bail();
            }
            if (*p == '>') { p++; break; }
            const char* n0 = p;
            while (p < end && nameChar(*p)) p++;
            if (p == n0) { fail("XML: attribute name expected"); return bail(); }
            std::string an(n0, p);
            ws();
            if (p >= end || *p != '=') { fail("XML: = expected"); return bail(); }
            p++;
            ws();
            if (p >= end || (*p != '"' && *p != '\'')) { fail("XML: quoted attribute value expected"); return bail(); }
            char q = *p++;
            const char* v0 = p;
            while (p < end && *p != q) p++;
            if (p >= end) { fail("XML: unterminated attribute"); return bail(); }
            const PathSet as = dead ? ps : kid(ps, an);
            if (!as.dead()) {
                std::string av = unescape(v0, p);
                if (!charge(an.size() + av.size())) return bail();
                cJSON_DeleteItemFromObject(obj, an.c_str());
                cJSON_AddItemToObject(obj, an.c_str(), value(av));
            }
            p++;
        }
        const PathSet textPlace = dead ? ps : kid(ps, "_text");
        std::string text;
        std::vector<std::string> order;
        std::map<std::string, cJSON*> kids;
        std::map<std::string, long> counts;   // children seen per tag: the position inside the list
        auto dropKids = [&]() { for (auto& kv : kids) if (kv.second) cJSON_Delete(kv.second); };
        for (;;) {
            if (p >= end) { fail("XML: unterminated element"); break; }
            if (*p != '<') {
                const char* t0 = p;
                while (p < end && *p != '<') p++;
                if (!textPlace.dead()) {
                    text += unescape(t0, p);
                    if (memBudget && text.size() > memBudget) { fail("not enough memory"); break; }
                }
                continue;
            }
            if (p + 1 < end && p[1] == '/') {
                p += 2;
                const char* c0 = p;
                while (p < end && nameChar(*p)) p++;
                if (std::string(c0, p) != tag) { fail("XML: closing tag does not match"); break; }
                ws();
                if (p >= end || *p != '>') { fail("XML: > expected"); break; }
                p++;
                depth--;
                if (dead) { *out = nullptr; return true; }
                bool nonSpace = false;
                for (char c : text) if (c != ' ' && c != '\t' && c != '\r' && c != '\n') nonSpace = true;
                if (nonSpace && !textPlace.dead()) {
                    if (!charge(text.size())) { dropKids(); return bail(); }
                    cJSON_AddItemToObject(obj, "_text", value(text));
                }
                for (const std::string& k : order) {
                    cJSON_DeleteItemFromObject(obj, k.c_str());
                    cJSON_AddItemToObject(obj, k.c_str(), kids[k]);
                    kids[k] = nullptr;
                }
                *out = obj;
                return true;
            }
            if (p + 3 < end && !memcmp(p, "<!--", 4)) {
                const char* e = p + 4;
                while (e + 2 < end && memcmp(e, "-->", 3)) e++;
                if (e + 2 >= end) { fail("XML: unterminated comment"); break; }
                p = e + 3;
                continue;
            }
            if (p + 8 < end && !memcmp(p, "<![CDATA[", 9)) {
                const char* e = p + 9;
                while (e + 2 < end && memcmp(e, "]]>", 3)) e++;
                if (e + 2 >= end) { fail("XML: unterminated CDATA"); break; }
                if (!textPlace.dead()) text.append(p + 9, e);
                p = e + 3;
                continue;
            }
            if (p + 1 < end && (p[1] == '?' || p[1] == '!')) {
                while (p < end && *p != '>') p++;
                if (p < end) p++;
                continue;
            }
            p++;
            std::string ct;
            if (!readName(ct)) break;
            const PathSet listPlace = dead ? ps : kid(ps, ct);
            long at = counts[ct]++;
            const PathSet cs = listPlace.dead() ? listPlace : elem(listPlace, at);
            cJSON* child = nullptr;
            if (!element(ct, cs, &child)) break;
            if (!dead && !listPlace.dead()) {
                if (child || keeps(listPlace, at)) {
                    cJSON*& list = kids[ct];
                    if (!list) {
                        if (!charge(ct.size())) { if (child) cJSON_Delete(child); break; }
                        list = cJSON_CreateArray();
                        order.push_back(ct);
                    }
                    if (!charge(0)) { if (child) cJSON_Delete(child); break; }
                    cJSON_AddItemToArray(list, child ? child : cJSON_CreateNull());   // an element nobody needs keeps its place for [index] paths
                }
            } else if (child) cJSON_Delete(child);
        }
        dropKids();
        return bail();
    }
};
}  // namespace

bool isXmlDoc(const uint8_t* d, size_t n) {
    size_t s = 0;
    if (n >= 3 && d[0] == 0xEF && d[1] == 0xBB && d[2] == 0xBF) s = 3;
    while (s < n && (d[s] == ' ' || d[s] == '\t' || d[s] == '\r' || d[s] == '\n')) s++;
    if (n - s < 4 || d[s] != '<') return false;
    if (!memcmp(d + s, "<?xml", 5)) return true;
    return isalpha(d[s + 1]) && memchr(d + s, '>', std::min<size_t>(n - s, 4096)) != nullptr;
}

cJSON* xmlToJson(const uint8_t* data, size_t size, std::string& error, SaveFormatInfo* info,
                 const std::vector<std::string>* keepPaths, size_t memoryBudget) {
    if (!isXmlDoc(data, size)) { error = "not an XML document"; return nullptr; }
    XmlParser xp;
    PathTrie trie;
    PathSet rootPlace = XmlParser::fullSet();
    if (keepPaths && !keepPaths->empty()) {
        if (!trie.build(*keepPaths, true)) { error = "unusable rule path"; return nullptr; }   // refined: selectors keep only what they read
        xp.trie = &trie;
        xp.memBudget = memoryBudget;
        rootPlace = trieRoot(trie);
    }
    xp.p = (const char*)data;
    xp.end = xp.p + size;
    for (;;) {   // the prolog: BOM, <?xml ?>, comments, <!DOCTYPE>
        if (xp.end - xp.p >= 3 && (uint8_t)xp.p[0] == 0xEF && (uint8_t)xp.p[1] == 0xBB && (uint8_t)xp.p[2] == 0xBF) xp.p += 3;
        xp.ws();
        if (xp.p + 1 < xp.end && xp.p[0] == '<' && (xp.p[1] == '?' || xp.p[1] == '!')) {
            if (xp.end - xp.p >= 4 && !memcmp(xp.p, "<!--", 4)) {
                const char* e = xp.p + 4;
                while (e + 2 < xp.end && memcmp(e, "-->", 3)) e++;
                xp.p = e + 3 <= xp.end ? e + 3 : xp.end;
            } else {
                while (xp.p < xp.end && *xp.p != '>') xp.p++;
                if (xp.p < xp.end) xp.p++;
            }
            continue;
        }
        break;
    }
    if (xp.p >= xp.end || *xp.p != '<') { error = "XML: root element expected"; return nullptr; }
    xp.p++;
    std::string tag;
    if (!xp.readName(tag)) { error = xp.err; return nullptr; }
    cJSON* root = nullptr;
    PathSet rootChild = xp.kid(rootPlace, tag);   // the top object has one member: the root element
    if (!xp.element(tag, rootChild, &root)) { error = xp.err.empty() ? "XML syntax error" : xp.err; return nullptr; }
    cJSON* top = cJSON_CreateObject();
    if (root) cJSON_AddItemToObject(top, tag.c_str(), root);
    if (info) info->summary = "XML document, root <" + tag + ">";
    return top;
}

bool XmlDoc::parse(std::vector<uint8_t>&& data) {
    cJSON* t = xmlToJson(data.data(), data.size(), error, &info, keepPaths.empty() ? nullptr : &keepPaths, memoryBudget);
    if (!t) return false;
    adopt(t, false);
    return true;
}
