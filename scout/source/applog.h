#pragma once

#include <string>
#include <vector>

// Appends timestamped lines to sdmc:/switch/TrophyScout/log.txt (opened and closed for each line, so a
// crash loses nothing). Read it over USB to see why a step failed.
namespace applog {

void setPath(const char* path);
void write(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
// Many lines at once (a hook search's log), the file opened only once: on the SD card opening it again for each of
// thousands of lines takes minutes.
void writeLines(const char* prefix, const std::vector<std::string>& lines);

} // namespace applog
