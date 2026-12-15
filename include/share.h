#pragma once
// Opt-in sharing of a compatibility scan (ZR on the Overview). After each scan the app asks; only when the player
// presses A does it send a copy of scan_bundle.json, gzipped and without the user id, to the TrophyNX collector
// (tools/share-worker/). The weekly "PC to Switch" workflow downloads the shared scans (tools/pc2switch/inbox.js)
// and drafts achievement lists from them. Shared saves are never published: only the lists made from them are.
#include "platform.h"
#include <cstdint>
#include <string>

// Collector address built into the app ("" = sharing is off and the app never asks). Set once the Worker of
// tools/share-worker/ is deployed. update.json "share_url" replaces it ("" there turns sharing off).
#define SHARE_URL_DEFAULT "https://trophynx-share.trophynx-share.workers.dev/upload"

// Core (host-testable) ---------------------------------------------------------------------------------------
// The address to use: update.json's "share_url" when the key is there, else SHARE_URL_DEFAULT. Only http(s) URLs.
std::string shareUrlFrom(const std::string& updateJsonText);
// Writes bundlePath to outPath gzipped, with the bundle's "user" value emptied. Streams: any bundle size.
bool makeShareUpload(const std::string& bundlePath, const std::string& outPath, uint64_t& rawBytes, uint64_t& gzBytes,
                     std::string& err);
// The collector's answer {"ok":true,"id":"..."}: the id, or "" with err = its "error" (or what was wrong).
std::string shareResponseId(int status, const std::string& body, std::string& err);

// App ---------------------------------------------------------------------------------------------------------
std::string shareUrl();   // from sdmc:/switch/TrophyNX/update.json
// Makes the upload next to the bundle, sends it and removes it. id = the collector's id for this scan (the player
// quotes it to have the scan deleted).
bool shareScan(const std::string& bundlePath, plat::ProgressFn progress, void* ctx, std::string& id, std::string& err);
