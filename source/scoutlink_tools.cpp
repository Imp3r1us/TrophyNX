// The Scout tab's tools for the running game (scoutlink.h): live check, recording and its events, memory search. The same
// code on the console and on a PC, where the running game is a made-up one (scoutlink_host.cpp).
#include "scoutlink.h"
#include "platform.h"
#include "tnx_paths.h"
#include "../scout/source/applog.h"
#include "../scout/source/eventsfile.h"
#include "../scout/source/game_selector.h"
#include "../scout/source/memscreen.h"
#include "../scout/source/naming.h"
#include "../scout/source/reflist.h"
#include <algorithm>
#include <map>

namespace {

std::string root() {   // Scout adds "/switch/..." itself
    std::string r = plat::sdRoot();
    while (!r.empty() && r.back() == '/') r.pop_back();
    return r;
}

std::vector<memsearch::Achievement> toScout(const std::vector<scoutlink::Choice>& in) {
    std::vector<memsearch::Achievement> out;
    for (const scoutlink::Choice& c : in) {
        memsearch::Achievement a;
        a.id = c.id;
        a.name = c.name;
        a.desc = c.desc;
        out.push_back(a);
    }
    return out;
}

bool steamList(uint64_t tid, reflist::List& out) {
    std::string why;
    const std::string path = root() + "/" TNX_SCOUT_DIR "/lists/" + selector::titleIdHex(tid) + ".txt";
    return pathExists(path) && reflist::load(path, out, why);
}

std::string text(const std::string& path) {
    std::vector<uint8_t> raw;
    return readFile(path, raw) ? std::string(raw.begin(), raw.end()) : std::string();
}

std::string scoutFile(const char* folder, uint64_t tid) { return root() + "/" TNX_SCOUT_DIR + folder + selector::titleIdHex(tid) + ".txt"; }
std::string hookFile(uint64_t tid) { return root() + "/" TNX_SCOUT_DIR "/hooks/" + selector::titleIdHex(tid) + "/hook.txt"; }
std::string listFile(uint64_t tid) { return root() + "/switch/TrophyNX/games/" + selector::titleIdHex(tid) + ".json"; }

}  // namespace

std::vector<scoutlink::Found> scoutlink::found(uint64_t tid) {
    std::vector<Found> out;
    hook::Info info;
    std::string why;
    if (!hook::parseInfo(text(hookFile(tid)), info, why) || info.record) return out;
    const naming::Links links = naming::parseLinks(text(scoutFile("/links/", tid)));
    for (const hook::Achievement& a : info.achievements) out.push_back({a.name, a.display, links.count(a.name) != 0});
    std::stable_sort(out.begin(), out.end(), [](const Found& a, const Found& b) { return a.shown.empty() > b.shown.empty(); });   // those left first
    return out;
}

std::vector<scoutlink::Choice> scoutlink::linkChoices(uint64_t tid, const std::string& name) {
    std::vector<Choice> out;
    reflist::List l;
    if (!steamList(tid, l)) return out;
    for (size_t i : naming::suggest(name, l)) out.push_back({naming::entryId(l.entries[i]), l.entries[i].name, l.entries[i].desc});
    return out;
}

bool scoutlink::link(uint64_t tid, const std::string& name, const std::string& id, bool& inList, std::string& why) {
    inList = false;
    reflist::List l;
    if (!steamList(tid, l)) { why = "no names list for this game"; return false; }
    naming::Links links = naming::parseLinks(text(scoutFile("/links/", tid)));
    for (auto it = links.begin(); it != links.end();) it = !id.empty() && it->second == id ? links.erase(it) : std::next(it);   // one name each
    links[name] = id.empty() ? "-" : id;
    const std::string list = listFile(tid), old = text(list);
    std::string hookText, listText;
    if (!naming::relink(text(hookFile(tid)), old, selector::titleIdHex(tid), l, links, hookText, listText, why)) return false;
    makeDirs(root() + "/" TNX_SCOUT_DIR "/links");
    if (!writeFile(scoutFile("/links/", tid), naming::linksText(links)) || !writeFile(hookFile(tid), hookText)) { why = "can't write on the SD card"; return false; }
    if (!listText.empty() && listText != old) {
        if (!writeFile(list, listText)) { why = "can't write " + list; return false; }
        inList = true;
    }
    applog::write("link: %s = %s", name.c_str(), links[name].c_str());
    return true;
}

int scoutlink::refreshPoints(const TickFn& tick) {
    int changed = 0, requests = 0;
    const std::string dir = root() + "/" TNX_SCOUT_DIR "/lists";
    for (const std::string& f : listDir(dir)) {
        if (f.size() != 20 || f.compare(16, 4, ".txt") != 0) continue;
        const uint64_t tid = strtoull(f.substr(0, 16).c_str(), nullptr, 16);
        std::string t = text(dir + "/" + f), why;
        reflist::List l;
        if (!reflist::parse(t, l, why) || !l.metaValue("grades").empty()) continue;   // done, or asked before
        if (!naming::hasGrades(l)) {
            if (requests == 5) break;   // the others next time
            requests++;
            const Grades g = fetchGrades(l.metaValue("appid"), l.metaValue("url"), tick);
            if (g.net == Net::Cancelled || g.net == Net::Offline) break;
            naming::addGrades(t, g.values, g.byId);
        }
        l = reflist::List();
        if (!reflist::parse(t, l, why) || !writeFile(dir + "/" + f, "# grades: checked\n" + t)) continue;
        std::string out;
        const size_t n = naming::regrade(text(listFile(tid)), l, out);
        if (n && writeFile(listFile(tid), out)) changed += (int)n;
        applog::write("points: %s: %u changed", f.c_str(), (unsigned)n);
    }
    return changed;
}

scoutlink::Names scoutlink::names(uint64_t tid) {
    Names n;
    reflist::List l;
    if (!steamList(tid, l)) return n;
    n.count = (int)l.entries.size();
    n.game = l.metaValue("title");
    if (n.game.empty()) n.game = l.source;
    return n;
}

std::vector<std::string> scoutlink::steamDetails(uint64_t tid, const std::vector<Choice>& shown) {
    std::vector<std::string> out(shown.size());
    reflist::List l;
    if (!steamList(tid, l)) return out;
    std::map<std::string, const reflist::Entry*> byId, byName;
    for (const reflist::Entry& e : l.entries) {
        if (!e.id.empty()) byId.emplace(reflist::plainNormalise(e.id), &e);
        if (!e.name.empty()) byName.emplace(reflist::plainNormalise(e.name), &e);
    }
    for (size_t i = 0; i < shown.size(); i++) {
        auto it = byId.find(reflist::plainNormalise(shown[i].id));
        if (it == byId.end()) { it = byName.find(reflist::plainNormalise(shown[i].name)); if (it == byName.end()) continue; }
        out[i] = it->second->desc;
    }
    return out;
}

livecheck::Report scoutlink::check() {
    start();
#ifndef __SWITCH__
    hostPlay();
#endif
    livecheck::Report r = livecheck::run(root());
    applog::write("check: %s state %d", selector::titleIdHex(r.tid).c_str(), (int)r.state);
    for (const std::string& l : r.lines) applog::write("check: %s", l.c_str());
    for (size_t i = 0; i < r.ran.size() && i < 100; i++) applog::write("check: ran %d x %s", r.ran[i].times, r.ran[i].function.c_str());
    return r;
}

std::vector<scoutlink::Choice> scoutlink::choices(uint64_t tid, const std::vector<Choice>& shown) {
    std::vector<Choice> out;
    for (const memsearch::Achievement& a : memsearch::choicesFor(root(), selector::titleIdHex(tid), toScout(shown)))
        out.push_back({a.id.empty() ? a.name : a.id, a.name.empty() ? a.id : a.name, a.desc});
    return out;
}

bool scoutlink::recording(uint64_t tid) { return eventsfile::recording(eventsfile::load(root(), selector::titleIdHex(tid))); }

bool scoutlink::setRecording(uint64_t tid, bool on, std::string& why) {
    const std::string id = selector::titleIdHex(tid);
    return eventsfile::save(root(), id, eventsfile::setRecording(eventsfile::load(root(), id), on), why);
}

bool scoutlink::recorderInstalled(uint64_t tid) {
    const std::string id = selector::titleIdHex(tid);
    std::vector<uint8_t> raw;
    hook::Info info;
    std::string why;
    return readFile(root() + "/" TNX_SCOUT_DIR "/hooks/" + id + "/hook.txt", raw) &&
           hook::parseInfo(std::string(raw.begin(), raw.end()), info, why) && info.record &&
           pathExists(root() + "/" TNX_EXEFS_PATCHES "/TrophyScout_" + id + "/" + info.build + ".ips");
}

std::vector<scoutlink::Event> scoutlink::events(uint64_t tid) {
    std::vector<Event> out;
    for (const hook::EventSpec& e : eventsfile::events(eventsfile::load(root(), selector::titleIdHex(tid)))) out.push_back({e.id, e.function});
    return out;
}

bool scoutlink::addEvent(uint64_t tid, const std::string& id, const livecheck::Ran& ran, const std::string& build, std::string& why) {
    const std::string t = selector::titleIdHex(tid);
    hook::EventSpec e;
    e.id = id;
    e.function = ran.function;
    e.note = hook::recordedNote(ran.address, build);
    applog::write("events: %s | %s | %s", id.c_str(), ran.function.c_str(), e.note.c_str());
    return eventsfile::save(root(), t, eventsfile::setEvent(eventsfile::load(root(), t), e), why);
}

bool scoutlink::removeEvent(uint64_t tid, const std::string& id, std::string& why) {
    const std::string t = selector::titleIdHex(tid);
    return eventsfile::save(root(), t, eventsfile::removeEvent(eventsfile::load(root(), t), id), why);
}

static_assert((uint32_t)scout::K_A == plat::BTN_A && (uint32_t)scout::K_B == plat::BTN_B && (uint32_t)scout::K_X == plat::BTN_X &&
              (uint32_t)scout::K_Y == plat::BTN_Y && (uint32_t)scout::K_UP == plat::BTN_UP && (uint32_t)scout::K_DOWN == plat::BTN_DOWN &&
              (uint32_t)scout::K_LEFT == plat::BTN_LEFT && (uint32_t)scout::K_RIGHT == plat::BTN_RIGHT && (uint32_t)scout::K_R == plat::BTN_R,
              "toolview.h's keys are plat::Button's");

bool scoutlink::memOpen(const MemHost& host, std::string& why) {
    start();
    memscreen::Host h;
    h.root = root();
    h.game_name = host.gameName;
    h.achievements = [host](u64 tid) { return toScout(host.shown(tid)); };
    h.keyboard = plat::keyboard;
    h.progress = host.progress;
    return memscreen::open(h, why);
}
bool scoutlink::memKeys(uint32_t keys) { return memscreen::update(keys) != memscreen::Step::Leave; }
void scoutlink::memSelect(int row) { if (row >= 0) memscreen::select((size_t)row); }
scout::View scoutlink::memView() { return memscreen::view(); }
bool scoutlink::memWroteRule() { return memscreen::wroteRule(); }
void scoutlink::memClose() { memscreen::close(); }
