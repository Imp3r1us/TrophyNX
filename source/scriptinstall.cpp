// Makes and installs a script hook from its recipe (scriptinstall.h).
#include "scriptinstall.h"
#include "platform.h"
#include "sha256.h"
#include "tnx_paths.h"
#include "../scout/source/hook.h"
#include "../scout/source/json.h"
#include <algorithm>
#include <cstdio>

namespace scriptinstall {

static const char* const SOURCE = "trophyscout-hook";   // what hook::uninstall takes out of a list

static std::string hex(uint64_t tid) {
    char t[17];
    snprintf(t, sizeof(t), "%016llX", (unsigned long long)tid);
    return t;
}

static bool readText(const std::string& path, std::string& out) {
    std::vector<uint8_t> raw;
    if (!readFile(path, raw)) return false;
    out.assign(raw.begin(), raw.end());
    return true;
}

static bool parseRecipe(const std::string& text, Recipe& out) {
    json::Value root;
    std::string why;
    if (!json::parse(text, root, why) || !root.isObject()) return false;
    const json::Value* s = root.get("script_hook");
    if (!s || !s->isObject()) return false;
    out.name = root.text("name");
    out.reader = root.text("reader");
    out.file = s->text("file");
    if (const json::Value* f = root.get("save_files")) for (const json::Value& v : f->items) if (v.isString()) out.saveFiles.push_back(v.s);
    const json::Value *edits = s->get("edits"), *achs = s->get("achievements");
    if (!edits || !edits->isArray() || !achs || !achs->isArray()) return false;
    for (const json::Value& e : edits->items) {
        if (e.text("find").empty()) return false;
        out.edits.push_back({e.text("find"), e.text("put")});
    }
    out.achievements = json::write(*achs);
    out.count = (int)achs->items.size();
    return scripthook::safePath(out.file) && !out.edits.empty() && !out.reader.empty();
}

bool findRecipe(const std::vector<std::string>& dirs, uint64_t tid, Recipe& out) {
    for (size_t i = dirs.size(); i-- > 0;) {
        std::string text;
        if (dirs[i].empty() || !readText(dirs[i] + "/" + hex(tid) + ".json", text)) continue;
        out = Recipe();
        out.tid = tid;
        return text.find("\"script_hook\"") != std::string::npos && parseRecipe(text, out);
    }
    return false;
}

bool applyEdits(const std::string& script, const Recipe& r, std::string& out, std::string& why) {
    out = script;
    for (const auto& e : r.edits) {
        const size_t at = out.find(e.first);
        if (at == std::string::npos || out.find(e.first, at + 1) != std::string::npos) {
            why = r.file + ": \"" + e.first + "\" is " + (at == std::string::npos ? "not in it" : "in it more than once");
            return false;
        }
        out.replace(at, e.first.size(), e.second);
    }
    return true;
}

// A file is already where the copy goes, and this app didn't write it.
static bool otherMod(const std::string& sdRoot, uint64_t tid, const std::string& file) {
    if (!pathExists(scripthook::copyPath(sdRoot, tid, file))) return false;
    scripthook::Installed in;
    return !scripthook::readNote(sdRoot, tid, in) || in.file != file || !scripthook::isInPlace(sdRoot, in);
}

Problem prepare(const std::string& sdRoot, const Recipe& r, const ReadFn& read, Prepared& out, std::string& why) {
    out = Prepared();
    if (otherMod(sdRoot, r.tid, r.file)) {
        why = scripthook::copyPath("", r.tid, r.file) + " is already there, from another mod";
        return Problem::OtherMod;
    }
    std::vector<uint8_t> raw;
    if (!read(r.tid, r.file, raw, out.note.version, why)) return Problem::Unreadable;
    if (!applyEdits(std::string(raw.begin(), raw.end()), r, out.script, why)) return Problem::OtherScript;
    out.recipe = r;
    out.note.tid = r.tid;
    out.note.name = r.name;
    out.note.file = r.file;
    out.note.sha256 = sha256Hex(out.script.data(), out.script.size());
    return Problem::None;
}

// The game's list on the SD card with the recipe's achievements, or a new list laid over the built-in one.
static bool addToList(const std::string& before, const Recipe& r, std::string& out, int& added, int& merged, std::string& why) {
    json::Value root = json::Value::object(), achs;
    if (!json::parse(r.achievements, achs, why)) return false;
    bool created = before.find_first_not_of(" \t\r\n") == std::string::npos;
    if (!created) {   // without what an earlier hook added
        std::string clean;
        if (!hook::unmergeList(before, clean, created, why) || (!created && !json::parse(clean, root, why))) return false;
    }
    if (created) {
        root = json::Value::object();
        root.set("title_id", json::Value::str(hex(r.tid)));
        root.set("name", json::Value::str(r.name));
    }
    if (!root.get("achievements")) root.set("achievements", json::Value::array());
    json::Value* list = root.get("achievements");
    if (!list->isArray()) { why = "the game's list on the SD card has no usable \"achievements\""; return false; }
    bool own = false;   // the player's own list replaces the built-in one: it must read the same save
    for (const json::Value& a : list->items) own = own || a.text("_source").compare(0, 11, "trophyscout") != 0;
    json::Value filesAdded = json::Value::array();
    if (own) {
        if (root.text("reader") != r.reader) { why = "the game's own list on the SD card doesn't read the save the same way"; return false; }
        if (!root.get("save_files")) root.set("save_files", json::Value::array());
        json::Value* files = root.get("save_files");
        for (const std::string& f : r.saveFiles) {
            if (std::any_of(files->items.begin(), files->items.end(), [&](const json::Value& v) { return v.s == f; })) continue;
            files->items.push_back(json::Value::str(f));
            filesAdded.items.push_back(json::Value::str(f));
        }
        list = root.get("achievements");
    }
    added = merged = 0;
    for (json::Value a : achs.items) {
        const std::string id = a.text("id");
        if (std::any_of(list->items.begin(), list->items.end(), [&](const json::Value& v) { return v.text("id") == id; })) { merged++; continue; }
        a.set("_source", json::Value::str(SOURCE));
        list->items.push_back(a);
        added++;
    }
    json::Value meta = json::Value::object();
    meta.set("note", json::Value::str("Added by Scout with its changed copy of the game's " + r.file + ". Removing the hook in TrophyNX takes both out."));
    meta.set("script", json::Value::str(r.file));
    meta.set("created_list", json::Value::boolean(created));
    if (!filesAdded.items.empty()) meta.set("save_files_added", filesAdded);
    root.set("_trophyscout_hook", meta);
    out = json::write(root);
    return true;
}

bool install(const std::string& sdRoot, const Prepared& p, int& added, int& merged, std::string& why) {
    const Recipe& r = p.recipe;
    if (!r.tid || p.script.empty()) { why = "nothing prepared"; return false; }
    if (otherMod(sdRoot, r.tid, r.file)) { why = "another mod has " + r.file; return false; }
    const std::string dir = sdRoot + "switch/TrophyNX/games", list = dir + "/" + hex(r.tid) + ".json";
    std::string before, after;
    const bool had = pathExists(list);
    if (had && !readText(list, before)) { why = "can't read " + list; return false; }
    if (!addToList(before, r, after, added, merged, why)) return false;
    scripthook::Installed old;
    if (scripthook::readNote(sdRoot, r.tid, old) && !scripthook::removeCopy(sdRoot, old)) { why = "can't replace the earlier copy"; return false; }

    // The note first: a copy without one would never be taken out after a game update.
    const std::string copy = scripthook::copyPath(sdRoot, r.tid, r.file);
    makeDirs(copy.substr(0, copy.rfind('/')));
    makeDirs(dir);
    bool ok = scripthook::writeNote(sdRoot, p.note);
    if (ok) {
        ok = writeFile(copy, p.script) && scripthook::isInPlace(sdRoot, p.note);
        if (ok && had) ok = writeFile(list + ".bak", before);
        if (ok) {
            ok = writeFile(list, after);
            if (!ok && had) writeFile(list, before);
            else if (!ok) remove(list.c_str());
        }
        if (!ok) remove(copy.c_str());   // half written: it isn't recognized as ours
    }
    if (!ok) {
        scripthook::removeNote(sdRoot, r.tid);
        why = "can't write to the SD card";
    }
    return ok;
}

bool uninstall(const std::string& sdRoot, uint64_t tid, std::string& why) {
    scripthook::Installed in;
    if (scripthook::readNote(sdRoot, tid, in) && !scripthook::removeCopy(sdRoot, in)) {
        why = "can't delete " + scripthook::copyPath(sdRoot, tid, in.file);
        return false;
    }
    scripthook::removeNote(sdRoot, tid);
    return true;
}

}  // namespace scriptinstall
