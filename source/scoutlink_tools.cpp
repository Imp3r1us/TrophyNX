// The Scout tab's tools for the running game (scoutlink.h): live check, recording and its events, memory search. The same
// code on the console and on a PC, where the running game is a made-up one (scoutlink_host.cpp).
#include "scoutlink.h"
#include "platform.h"
#include "tnx_paths.h"
#include "../scout/source/applog.h"
#include "../scout/source/eventsfile.h"
#include "../scout/source/game_selector.h"
#include "../scout/source/memscreen.h"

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

}  // namespace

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
