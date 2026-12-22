#pragma once

// switch/TrophyScout/events/<TID>.txt, written from the console's menus: "id | function | note" lines (hook.h's
// EventSpec), and a first line "record" while the game is being recorded. The analysis makes a recording hook when it
// says "record", else hooks its functions. Comments and lines written by hand are kept.
#include "hook.h"

#include <string>
#include <vector>

namespace eventsfile {

bool recording(const std::string& text);
std::vector<hook::EventSpec> events(const std::string& text);
// The new text; "" when nothing but comments is left (the file is then deleted: an empty one would stop a normal analysis).
std::string setRecording(const std::string& text, bool on);
std::string setEvent(const std::string& text, const hook::EventSpec& e);   // replaces the lines of the same id or function
std::string removeEvent(const std::string& text, const std::string& id);

std::string load(const std::string& root, const std::string& tid);
bool save(const std::string& root, const std::string& tid, const std::string& text, std::string& why);

} // namespace eventsfile
