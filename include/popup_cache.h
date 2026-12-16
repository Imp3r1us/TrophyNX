/// @file popup_cache.h
/// Ready-to-draw pictures and sounds for the popups, kept on the SD card (<data>/cache/), so the live module never
/// decodes a JPEG / PNG or synthesizes a sound while a game runs: decoding a game icon took about 450 KB for a moment
/// (the 144 KB control data, the 256x256 picture, the decoder), the cached icon is a 39 KB file read as it is.
/// The app writes them when it lists the games (icons) and when the popup settings change (sounds); the live module
/// writes any that are missing the first time it needs them. Portable: tested on PC (host/test/test_popup_cache.cpp).
#pragma once
#include "popup_draw.h"
#include <cstdint>
#include <cstdio>
#include <string>

/// Inner size of the classic card's icon frame (lroundf((72 - 6) * POPUP_SCALE)): icons are cached at this size.
static const int POPUP_ICON_SIDE = 99;

/// <data>/cache/icons/<TITLEID>.rgba: the game's icon. <data>/cache/art/<TITLEID>/<id>.rgba: an achievement's own art.
std::string popupIconCachePath(const std::string& dataDir, uint64_t titleId);
std::string popupArtCachePath(const std::string& dataDir, uint64_t titleId, const std::string& achId);
/// Stamp of a source file (size and modification time): a cached picture with another stamp is out of date.
uint32_t popupCacheStamp(uint64_t size, uint64_t mtime);

/// File: "TNXI", stamp, width, height (u32 each, little endian), then straight RGBA8 rows.
/// Read: false if missing, damaged, not w x h when w > 0, or stamped differently.
bool popupCacheRead(const std::string& path, uint32_t stamp, PopupImage& out, int w = 0, int h = 0);
/// Write (folders created, written to a .tmp then renamed). False if the SD card refused.
bool popupCacheWrite(const std::string& path, uint32_t stamp, const PopupImage& img);

/// Sounds: <data>/cache/sound/<name>.pcm = "TNXS", stamp, frame count, 0, then 48 kHz stereo int16.
/// Name: "chime-<tier>-<volume>", "fanfare-<tier>-<volume>", "custom-<volume>" (stamp: the WAV's).
std::string popupSoundCachePath(const std::string& dataDir, const std::string& name);
std::string popupSoundName(const std::string& sound, int tier, int volume);   ///< sound: popup.json "sound"
bool popupSoundCacheWrite(const std::string& path, uint32_t stamp, const int16_t* pcm, size_t frames);
/// Opens it for streaming: the file positioned on the first sample and its frame count. nullptr if missing / stale.
FILE* popupSoundCacheOpen(const std::string& path, uint32_t stamp, size_t& frames);

/// Built-in sounds (chime, fanfare) are stamped with this: bump it when jingle.cpp changes how they sound.
static const uint32_t POPUP_SOUND_BUILTIN_STAMP = 1;

/// What the app prepares (it has plenty of memory; the live module then only reads files):
/// the game icon, from the JPEG of its control data (written when missing, or always with overwrite);
bool popupPrepareIcon(const std::string& dataDir, uint64_t titleId, const uint8_t* jpeg, size_t size, bool overwrite = false);
/// the four tiers of a sound at a volume (sound: popup.json "sound"; "off" does nothing). False if one failed.
bool popupPrepareSounds(const std::string& dataDir, const std::string& sound, int volume);

/// Creates every folder of path's parent ("a/b/c.txt" -> a, a/b).
void popupCacheMakeParents(const std::string& path);
