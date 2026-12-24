#pragma once
/// @file scan.h
/// Compatibility scan (ZR on the Overview): for every installed game, mounts the save read-only, lists its
/// files, guesses each file's format and writes, in the data folder:
///   scan_bundle.json  machine-readable report + copies of readable saves (base64), for
///                     tools/pc2switch/draft.js and Save Lab — one file to upload from a phone
///   scan_report.txt   the same verdicts in plain text
/// Nothing is modified on the console besides those two files.
#include "achievements.h"
#include <string>

struct ScanGame {   // one game of the scan, for the share list
    uint64_t id = 0;
    std::string name, reader, verdict;
    uint64_t bytes = 0;   // all its save files
    int files = 0;
    uint32_t version = 0;      // sent from the game's page: its installed version (0 = not known)
    bool unreadable = false;   // sent from the game's page: the game has a list, which can't read this save
};

struct ScanSummary {
    int games = 0, withSave = 0, supported = 0, draftable = 0, text = 0, binary = 0, encrypted = 0;
    size_t bytesCopied = 0;
    std::string bundlePath, error;
    std::vector<ScanGame> list;   // games with at least one save file
};

/// Format of one file's bytes: "json", "byml", "xml", "text", "compressed", "encrypted", "binary", "empty".
/// deep = data is the whole file and tree formats are confirmed by parsing it; !deep = data is only the file's start
/// and the format comes from its signature (files the scan won't copy: no need to parse them).
std::string scanFormat(const std::vector<uint8_t>& data, double* entropyOut = nullptr, bool deep = true);
/// Game verdict from its files' formats and whether a save-based set already exists.
std::string scanVerdict(const std::vector<std::string>& formats, bool hasReader);

bool runCompatibilityScan(Library& lib, plat::ProgressFn progress, void* ctx, ScanSummary& out);

/// Save backup for sharing (like JKSV, but one JSON): every file of each game, whatever its format, base64, in the
/// scan bundle's format with "backup": true and no user id. False + err when a save can't be read or written.
bool writeSaveBackup(const std::vector<ScanGame>& games, const std::string& outPath, uint64_t& rawBytes, std::string& err);
