#pragma once
/// @file scoutlink_script.h
/// Script hooks behind scoutlink.h, shared by the console's side and the PC stand-in (source/scoutlink_script.cpp).
#include "scoutlink.h"
#include "scriptinstall.h"
#include "../scout/source/scriptscan.h"

namespace scoutlink {

/// True when the game has a recipe (and isn't being recorded): `out` is filled, and nothing else is to be analyzed.
bool scriptAnalyze(uint64_t tid, const std::string& name, const scriptinstall::ReadFn& read, Report& out);
/// The last scriptAnalyze() made a copy for this game: install() installs it.
bool scriptReady(uint64_t tid);
bool scriptInstall(int& added, int& merged, std::string& why);
/// Puts what the search of the readable scripts found in the report, and in the log.
void scriptFinds(const scriptscan::Finds& r, Report& out);
void scriptRelease();

}  // namespace scoutlink
