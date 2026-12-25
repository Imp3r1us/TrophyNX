// The Scout tab's tools for the running game (scoutlink.h): live check, recording and its events, memory search. The same
// code on the console and on a PC, where the running game is a made-up one (scoutlink_host.cpp).
#include "scoutlink.h"
#include "platform.h"
#include "tnx_paths.h"
#include "../scout/source/applog.h"
#include "../scout/source/deduce.h"
#include "../scout/source/eventsfile.h"
#include "../scout/source/game_selector.h"
#include "../scout/source/memscreen.h"
#include "../scout/source/reflist.h"
#include "../scout/source/steam.h"
#include <cstdlib>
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
    return pathExists(path) && reflist::load(path, out, why) && steam::listFits(selector::titleIdHex(tid), out.metaValue("ids"));
}

}  // namespace

scoutlink::Names scoutlink::names(uint64_t tid) {
    Names n;
    reflist::List l;
    if (!steamList(tid, l)) { n.wanted = steam::builtinApp(selector::titleIdHex(tid)).id != 0; return n; }
    n.count = (int)l.entries.size();
    n.game = l.metaValue("title");
    if (n.game.empty()) n.game = l.source;
    if (reflist::fromPsn(l.source)) n.store = Store::PlayStation;
    else n.app = atoll(l.metaValue("appid").c_str());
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

static bool numberOf(const std::string& id, long long& n) {   // achievement_12: only Scout's own numbered ids
    static const std::string PREFIX = "achievement_";
    if (id.compare(0, PREFIX.size(), PREFIX) != 0 || id.size() > PREFIX.size() + 4 || id.size() == PREFIX.size() ||
        id.find_first_not_of("0123456789", PREFIX.size()) != std::string::npos) return false;
    n = atoll(id.c_str() + PREFIX.size());
    return true;
}

scoutlink::ByOrder scoutlink::byOrder(uint64_t tid, const std::vector<std::string>& ids, const std::map<std::string, std::string>& known) {
    ByOrder out;
    reflist::List l;
    if (!steamList(tid, l) || l.entries.size() < 4) return out;
    std::vector<std::pair<long long, int>> pairs;
    for (const auto& k : known) {
        long long n = 0;
        if (!numberOf(k.first, n)) continue;
        for (size_t i = 0; i < l.entries.size(); i++)
            if (reflist::plainNormalise(l.entries[i].name) == reflist::plainNormalise(k.second)) { pairs.push_back({n, (int)i}); break; }
    }
    const deduce::Order o = deduce::orderOf(pairs);
    if (o.against) return out;   // one that doesn't follow it is enough: this isn't the order
    out.agree = o.agree;
    for (const std::string& id : ids) {
        long long n = 0;
        if (!numberOf(id, n) || n < o.shift || n - o.shift >= (long long)l.entries.size()) continue;
        const reflist::Entry& e = l.entries[(size_t)(n - o.shift)];
        if (!e.name.empty()) out.next[id] = {e.id.empty() ? e.name : e.id, e.name, e.desc};
    }
    return out;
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
