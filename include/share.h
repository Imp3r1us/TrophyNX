#pragma once
/// Opt-in sharing of saves (ZR on the Overview). After each scan the app lists the games with a save; the player ticks
/// the ones to share and presses X. Every save file of those games (a backup, like JKSV) goes, gzipped and without the
/// user id, to the TrophyNX collector (tools/share-worker/), in uploads of at most SHARE_BATCH_BYTES. The weekly "PC to Switch" workflow downloads the shared scans (tools/pc2switch/inbox.js)
/// and drafts achievement lists from them. Shared saves are never published: only the lists made from them are.
#include "platform.h"
#include "scan.h"
#include <cstdint>
#include <string>
#include <vector>

/// Collector address built into the app ("" = sharing is off and the app never asks). Set once the Worker of
/// tools/share-worker/ is deployed. update.json "share_url" replaces it ("" there turns sharing off).
#define SHARE_URL_DEFAULT "https://trophynx-share.trophynx-share.workers.dev/upload"

/// Save bytes in one upload (the collector takes 32 MB gzipped; base64 of an incompressible save gzips to about its size).
static const uint64_t SHARE_BATCH_BYTES = 24ull << 20;

// Core (host-testable) ---------------------------------------------------------------------------------------
/// Groups games (their save sizes, in order) into uploads of at most maxBytes each. A game bigger than maxBytes alone
/// is left out (tooBig).
std::vector<std::vector<size_t>> shareBatches(const std::vector<uint64_t>& sizes, uint64_t maxBytes, std::vector<size_t>* tooBig = nullptr);
/// The address to use: update.json's "share_url" when the key is there, else SHARE_URL_DEFAULT. Only http(s) URLs.
std::string shareUrlFrom(const std::string& updateJsonText);
/// Writes bundlePath to outPath gzipped, with the bundle's "user" value emptied. Streams: any bundle size.
bool makeShareUpload(const std::string& bundlePath, const std::string& outPath, uint64_t& rawBytes, uint64_t& gzBytes,
                     std::string& err);
/// The collector's answer {"ok":true,"id":"..."}: the id, or "" with err = its "error" (or what was wrong).
std::string shareResponseId(int status, const std::string& body, std::string& err);

// App ---------------------------------------------------------------------------------------------------------
std::string shareUrl();   // from sdmc:/switch/TrophyNX/update.json
/// Gzips the JSON file, posts it and removes it. Its id, or "" with err. Retries a few times on 429 (the collector's rate limit).
std::string postShareFile(const std::string& url, const std::string& json, plat::ProgressFn progress, void* ctx, std::string& err);
struct ShareResult {
    int sentGames = 0;
    std::vector<std::string> ids;   // the collector's ids (also appended to <data>/shared_scans.txt, to ask for deletion)
    std::string error;              // "" when every game was sent
};
/// Backs up and sends the games, one upload per batch (waits and retries when the collector says "too many uploads").
ShareResult shareGames(const std::vector<ScanGame>& games, plat::ProgressFn progress, void* ctx);
