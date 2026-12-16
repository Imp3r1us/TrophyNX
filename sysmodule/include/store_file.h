/// @file store_file.h
/// The unlock file (<data>/unlocks/<user>.json: a flat JSON object "TITLEID/achId": unix time, written by the app too)
/// read and updated in 4 KB pieces. The module used to parse the whole file into a cJSON tree and copy every entry of
/// every game into a map (about 150 bytes each: 75 KB for 500 unlocks) several times a minute while a game ran; it
/// now keeps only the running game's entries and never holds the whole file. Portable: host/test/test_store_file.cpp.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>

/// Calls fn(key, value) for each "key": number pair whose key starts with prefix (all when empty).
/// Values that are not numbers are skipped (like the old reader). False if the file is missing or not a JSON object.
bool storeScan(const std::string& path, const std::string& prefix, const std::function<void(const std::string&, uint64_t)>& fn);

/// Writes the file again with the entries of `add` that it doesn't have yet, in key order like the app writes it
/// (entries already there keep their time). Written to <path>.tmp, then renamed. A file that can't be read as a JSON
/// object is kept as <path>.bad and a new one is started. Returns how many entries were added, -1 if writing failed.
int storeMerge(const std::string& path, const std::map<std::string, uint64_t>& add);
