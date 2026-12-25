#include "truetrophies.h"

#include <algorithm>
#include <map>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace truetrophies {

const char* const kSitemapUrl = "https://www.truetrophies.com/sitemapgameitems.xml";

namespace {

const char* const kHost = "https://www.truetrophies.com";

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && static_cast<unsigned char>(s[a]) <= ' ') ++a;
    while (b > a && static_cast<unsigned char>(s[b - 1]) <= ' ') --b;
    return s.substr(a, b - a);
}

// No '|' (the list's field separator), whitespace collapsed.
std::string clean(const std::string& in) {
    std::string out;
    bool space = false;
    for (char c : in) {
        if (c == '|') c = '/';
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            space = !out.empty();
            continue;
        }
        if (space) out.push_back(' ');
        space = false;
        out.push_back(c);
    }
    return out;
}

void utf8(std::string& out, unsigned long cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x110000) {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

// Tags dropped (<br> as a space), entities decoded.
std::string text(const std::string& html) {
    std::string out;
    for (size_t i = 0; i < html.size();) {
        const char c = html[i];
        if (c == '<') {
            const size_t e = html.find('>', i);
            if (e == std::string::npos) break;
            out.push_back(' ');
            i = e + 1;
        } else if (c == '&') {
            const size_t e = html.find(';', i);
            if (e == std::string::npos || e - i > 10) {
                out.push_back(c);
                ++i;
                continue;
            }
            const std::string ent = html.substr(i + 1, e - i - 1);
            if (ent == "amp") out.push_back('&');
            else if (ent == "lt") out.push_back('<');
            else if (ent == "gt") out.push_back('>');
            else if (ent == "quot") out.push_back('"');
            else if (ent == "apos") out.push_back('\'');
            else if (ent == "nbsp") out.push_back(' ');
            else if (!ent.empty() && ent[0] == '#') {
                const bool hex = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X');
                utf8(out, std::strtoul(ent.c_str() + (hex ? 2 : 1), nullptr, hex ? 16 : 10));
            } else {
                out += html.substr(i, e - i + 1);
            }
            i = e + 1;
        } else {
            out.push_back(c);
            ++i;
        }
    }
    return trim(clean(out));
}

bool oneOf(const std::string& w, std::initializer_list<const char*> words) {
    for (const char* x : words) {
        if (w == x) return true;
    }
    return false;
}

// Latin-1's accented letters without their accent (UTF-8 C3 80..BF), 0 for the others.
char plainLetter(unsigned char second) {
    static const char kPlain[] = "aaaaaa.ceeeeiiii.nooooo.ouuuuy..aaaaaa.ceeeeiiii.nooooo.ouuuuy.y";
    const char c = second >= 0x80 && second < 0xC0 ? kPlain[second - 0x80] : '.';
    return c == '.' ? 0 : c;
}

std::string cleanTitle(std::string title) {
    for (const char* sign : {"\xE2\x84\xA2", "\xC2\xAE", "\xC2\xA9"}) {   // TM, (R), (C)
        for (size_t at; (at = title.find(sign)) != std::string::npos;) title.erase(at, std::strlen(sign));
    }
    for (const char* suf : {" for Nintendo Switch", " Nintendo Switch Edition", " Nintendo Switch"}) {
        const size_t n = std::strlen(suf);
        if (title.size() > n && title.compare(title.size() - n, n, suf) == 0) title.erase(title.size() - n);
    }
    return title;
}

// A path's name, platform and region.
Page pageOf(const std::string& path) {
    std::vector<std::string> words;   // the slug's words
    const std::string slug = path.size() > 15 ? path.substr(6, path.size() - 6 - 9) : std::string();
    for (size_t b = 0; b <= slug.size();) {
        size_t e = slug.find('-', b);
        if (e == std::string::npos) e = slug.size();
        if (e > b) words.push_back(slug.substr(b, e - b));
        b = e + 1;
    }
    Page p;
    p.path = path;
    // Platform and region words come last ("Persona-4-Golden-Japanese-Vita").
    while (words.size() > 1) {
        const std::string& w = words.back();
        if (p.platform.empty() && p.region.empty() && oneOf(w, {"PS3", "PS4", "PS5", "Vita"})) p.platform = w;
        else if (p.region.empty() && oneOf(w, {"European", "Asian", "Japanese", "Korean", "Chinese", "NA", "EU", "JP"})) p.region = w;
        else break;
        words.pop_back();
    }
    for (const auto& w : words) p.name += (p.name.empty() ? "" : " ") + w;
    return p;
}

int regionRank(const Page& p) {
    return p.region.empty() ? 0 : p.region == "European" ? 1 : p.region == "Asian" ? 2 : 3;
}

// 0: the exact title, 1: the title + Remastered / HD..., -1: another name.
int titleMatch(const std::string& name_key, const std::string& want) {
    if (name_key == want) return 0;
    if (name_key.compare(0, want.size(), want) != 0) return -1;
    return oneOf(name_key.substr(want.size()), {"remastered", "hd", "remaster", "definitiveedition", "completeedition",
                                                "goldenedition", "deluxeedition", "gameoftheyearedition"}) ? 1 : -1;
}

// A name's words, as key() writes them. Apostrophes join ("Assassin's" -> "assassins"), the rest separates.
std::vector<std::string> wordsOf(const std::string& s) {
    std::vector<std::string> out;
    std::string raw;
    auto end = [&] {
        const std::string k = key(raw);
        if (!k.empty()) out.push_back(k);
        raw.clear();
    };
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == '\'') continue;
        if (c == 0xE2 && s.compare(i, 3, "\xE2\x80\x99") == 0) i += 2;   // a curly apostrophe
        else if (c == 0xC3 && i + 1 < s.size()) raw += s.substr(i++, 2);
        else if (c < 0x80 && key(std::string(1, s[i])).empty()) end();
        else raw.push_back(s[i]);
    }
    end();
    return out;
}

} // namespace

std::string pageUrl(const std::string& path) { return kHost + path; }

std::vector<std::string> pathsFromSitemap(const std::string& xml) {
    std::vector<std::string> out;
    for (size_t at = xml.find("<loc>"); at != std::string::npos; at = xml.find("<loc>", at + 5)) {
        const size_t e = xml.find("</loc>", at);
        if (e == std::string::npos) break;
        std::string url = trim(xml.substr(at + 5, e - at - 5));
        if (url.compare(0, std::strlen(kHost), kHost) == 0) url = url.substr(std::strlen(kHost));
        if (url.compare(0, 6, "/game/") == 0 && url.size() > 15 && url.compare(url.size() - 9, 9, "/trophies") == 0) {
            out.push_back(url);
        }
    }
    return out;
}

std::string key(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (static_cast<unsigned char>(c) == 0xC3 && i + 1 < s.size()) {
            if (const char plain = plainLetter(static_cast<unsigned char>(s[++i]))) out.push_back(plain);
        } else if (c >= 'A' && c <= 'Z') out.push_back(static_cast<char>(c + 32));
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out.push_back(c);
    }
    return out;
}

std::vector<Page> candidates(const std::vector<std::string>& paths, const std::string& switch_title) {
    const std::string want = key(cleanTitle(switch_title));
    std::vector<Page> out;
    if (want.size() < 3) return out;
    for (const auto& path : paths) {
        Page p = pageOf(path);
        const int extra = titleMatch(key(p.name), want);
        if (extra < 0) continue;
        p.rank = extra * 10 + regionRank(p);
        out.push_back(p);
    }
    std::stable_sort(out.begin(), out.end(), [](const Page& a, const Page& b) { return a.rank < b.rank; });
    return out;
}

std::vector<Page> search(const std::vector<std::string>& paths, const std::string& term, size_t limit) {
    const std::string title = cleanTitle(term);
    const std::string want = key(title);
    std::vector<Page> out;
    if (want.size() < 2) return out;
    const std::vector<std::string> all = wordsOf(title);
    std::vector<std::string> main;   // the words that tell games apart
    for (const auto& w : all) {
        if (w.size() >= 3 && !oneOf(w, {"the", "and", "for", "edition"})) main.push_back(w);
    }
    for (const auto& path : paths) {
        Page p = pageOf(path);
        const std::vector<std::string> have = wordsOf(p.name);
        std::string joined;
        for (const auto& w : have) joined += w;
        // A word of 3 letters or more can be the start of one ("theatr"), or be joined on the site ("CHAOSCHILD").
        auto has = [&](const std::string& w) {
            if (w.size() >= 5 && joined.find(w) != std::string::npos) return true;
            return std::any_of(have.begin(), have.end(), [&](const std::string& h) {
                return h == w || (w.size() >= 3 && h.compare(0, w.size(), w) == 0);
            });
        };
        const int extra = titleMatch(joined, want);
        const size_t found = static_cast<size_t>(std::count_if(main.begin(), main.end(), has));
        int tier;
        if (extra >= 0) tier = extra;
        else if (want.size() >= 3 && joined.compare(0, want.size(), want) == 0) tier = 2;
        else if (std::all_of(all.begin(), all.end(), has)) tier = 3;
        else if (have.size() >= 2 && joined.size() >= 6 && want.compare(0, joined.size(), joined) == 0) tier = 4;   // "... The End of YoRHa Edition"
        else if (main.size() >= 2 && found * 3 >= main.size() * 2) tier = 4 + static_cast<int>(main.size() - found);
        else continue;
        p.rank = tier * 10 + regionRank(p);
        out.push_back(p);
    }
    std::stable_sort(out.begin(), out.end(), [](const Page& a, const Page& b) {
        return a.rank != b.rank ? a.rank < b.rank : a.name.size() < b.name.size();
    });
    if (out.size() > limit) out.resize(limit);
    return out;
}

int sure(const std::vector<Page>& pages) {
    int best = -1;
    size_t exact = 0;
    bool old = false;
    for (size_t i = 0; i < pages.size() && pages[i].rank == 0; ++i) {
        ++exact;
        old = old || oneOf(pages[i].platform, {"PS3", "Vita"});
        if (best < 0 || (pages[i].platform.empty() && !pages[static_cast<size_t>(best)].platform.empty())) best = static_cast<int>(i);
    }
    return exact > 1 && old ? -1 : best;
}

std::string label(const Page& page) {
    std::string s = page.platform;
    if (!page.region.empty()) s += (s.empty() ? "" : ", ") + page.region;
    return s.empty() ? page.name : page.name + " (" + s + ")";
}

std::vector<reflist::Entry> parseTrophies(const std::string& html) {
    std::vector<reflist::Entry> out;
    static const char kItem[] = "<li style=\"--t:";
    for (size_t at = html.find(kItem); at != std::string::npos; at = html.find(kItem, at + 1)) {
        const size_t li_end = html.find("</li>", at);
        if (li_end == std::string::npos) break;
        const std::string li = html.substr(at, li_end - at);
        const long number = std::strtol(li.c_str() + std::strlen(kItem), nullptr, 10);
        const size_t a = li.find("class=\"title\"");
        if (a == std::string::npos || number < 0 || number > 9999) continue;
        const size_t a_gt = li.find('>', a), a_end = li.find("</a>", a);
        if (a_gt == std::string::npos || a_end == std::string::npos || a_end < a_gt) continue;
        reflist::Entry e;
        e.name = text(li.substr(a_gt + 1, a_end - a_gt - 1));
        const size_t p = li.find("<p", a_end);
        if (p != std::string::npos) {
            const size_t p_gt = li.find('>', p), p_end = li.find("</p>", p);
            if (p_gt != std::string::npos && p_end != std::string::npos && p_end > p_gt) {
                e.hidden = li.substr(p, p_gt - p).find("Secret") != std::string::npos;
                e.desc = text(li.substr(p_gt + 1, p_end - p_gt - 1));
            }
        }
        if (e.name.empty()) continue;
        char id[24];
        std::snprintf(id, sizeof(id), "TROPHY_%03ld", number);
        e.id = id;
        if (std::any_of(out.begin(), out.end(), [&](const reflist::Entry& x) { return x.id == e.id; })) continue;
        out.push_back(e);
    }
    return out;
}

bool rekey(std::vector<reflist::Entry>& entries, const Keys& keys) {
    const size_t n = keys.order.size();
    if (n == 0 || (entries.size() != n && entries.size() != n + 1)) return false;
    std::vector<reflist::Entry> out = entries;
    const bool numbered = keys.numbers.size() == n &&
                          std::all_of(keys.numbers.begin(), keys.numbers.end(), [](int x) { return x >= 0; });
    for (size_t k = 0; k < n; ++k) {
        size_t at = entries.size();
        if (numbered) {
            char id[24];
            std::snprintf(id, sizeof(id), "TROPHY_%03d", keys.numbers[k]);
            for (size_t i = 0; i < entries.size(); ++i) {
                if (entries[i].id == id) at = i;
            }
        } else {
            at = k + (entries.size() - n);   // the Platinum first when the page has one more
        }
        if (at >= entries.size() || out[at].id.rfind("TROPHY_", 0) != 0) return false;   // missing or taken twice
        out[at].id = keys.order[k];
    }
    entries = out;
    return true;
}

std::string listText(const std::string& path, const std::string& retrieved, const std::string& tid,
                     const std::vector<reflist::Entry>& entries, const Keys* keys) {
    std::string slug = path.size() > 15 ? path.substr(6, path.size() - 15) : path;
    std::string t = "# TrophyScout reference list: id | name | description | hidden\n";
    t += "# source: TrueTrophies " + slug + "\n# title: " + label(pageOf(path)) + "\n";
    t += "# url: " + pageUrl(path) + "\n# retrieved: " + retrieved + "\n";
    if (!tid.empty()) t += "# tid: " + tid + "\n";
    if (keys) {
        t += "# ids: the game's own keys" + (keys->from.empty() ? std::string() : " (order from " + keys->from + ")") +
             (!keys->numbers.empty() && keys->numbers[0] >= 0 ? ", by PSN number" : ", by position") +
             "; TROPHY_<n> = the trophy's PSN number\n";
    } else {
        t += "# ids: TROPHY_<n> = the trophy's PSN number (the page's order, the Platinum first)\n";
    }
    t += "# fetched by: TrophyScout on the console\n";
    for (const auto& e : entries) {
        t += clean(e.id) + " | " + clean(e.name) + " | " + clean(e.desc) + (e.hidden ? " | hidden" : "") + "\n";
    }
    return t;
}

bool fits(size_t entries, size_t slots) {
    if (entries == 0) return false;
    return slots == 0 || entries == slots || entries + 1 == slots;
}

const char* const kNoDescriptions = "# descriptions: none found for the hidden achievements\n";

namespace {
struct Line {
    size_t at = 0, end = 0;                 // in the text, without the line break
    std::vector<std::string> fields;        // id, name, description[, hidden]
};
// The achievements of a list file that says it is from Steam (4 fields at most, 3 at least), none for another one.
std::vector<Line> steamLines(const std::string& t) {
    std::vector<Line> out;
    if (t.find("# source: Steam ") == std::string::npos) return out;
    for (size_t at = 0; at < t.size();) {
        size_t end = t.find('\n', at);
        if (end == std::string::npos) end = t.size();
        if (t[at] != '#') {
            Line l;
            l.at = at;
            l.end = end;
            for (size_t p = at; p <= end;) {
                size_t bar = t.find('|', p);
                if (bar == std::string::npos || bar > end) bar = end;
                l.fields.push_back(trim(t.substr(p, bar - p)));
                p = bar + 1;
            }
            if (l.fields.size() == 3 || l.fields.size() == 4) out.push_back(l);
        }
        at = end + 1;
    }
    return out;
}
} // namespace

bool wantsDescriptions(const std::string& list_text) {
    if (list_text.find("# descriptions:") != std::string::npos) return false;
    for (const Line& l : steamLines(list_text)) {
        if (l.fields[2].empty() && !l.fields[1].empty()) return true;
    }
    return false;
}

std::string withDescriptions(const std::string& list_text, const std::vector<reflist::Entry>& trophies, const std::string& slug, size_t& filled) {
    filled = 0;
    const std::vector<Line> lines = steamLines(list_text);
    std::map<std::string, std::string> texts;   // name -> description, "" when two trophies share the name
    for (const auto& e : trophies) {
        const std::string k = reflist::plainNormalise(e.name);
        if (k.size() < 3) continue;             // no Latin letter or digit: nothing to compare
        const auto had = texts.emplace(k, e.desc);
        if (!had.second && had.first->second != e.desc) had.first->second.clear();
    }
    size_t common = 0;
    for (const Line& l : lines) common += texts.count(reflist::plainNormalise(l.fields[1]));
    if (common < 3 || common * 2 < std::min(lines.size(), trophies.size())) return list_text;
    std::string out;
    size_t from = 0;
    for (const Line& l : lines) {
        if (!l.fields[2].empty()) continue;
        const auto it = texts.find(reflist::plainNormalise(l.fields[1]));
        if (it == texts.end() || it->second.empty()) continue;
        out += list_text.substr(from, l.at - from) + l.fields[0] + " | " + l.fields[1] + " | " + clean(it->second);
        if (l.fields.size() == 4) out += " | " + l.fields[3];
        from = l.end;
        ++filled;
    }
    if (!filled) return list_text;
    out += list_text.substr(from);
    const size_t first = lines[0].at;           // nothing before it was changed
    out.insert(first, "# descriptions: " + std::to_string(filled) + " hidden one(s) from TrueTrophies " + slug + "\n");
    return out;
}

} // namespace truetrophies
