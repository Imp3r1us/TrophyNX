#pragma once

// One game's whole analysis (main, its files, the unlock hook, the reports), without any screen: called by
// TrophyScout's own console UI (main.cpp) and by TrophyNX's Scout tab, which carries a copy of these sources.

#include "analyzer.h"
#include "game_selector.h"
#include "hook.h"
#include "nso.h"
#include "scanner.h"

#include <functional>
#include <string>
#include <vector>

namespace scout {

constexpr int kStages = 7;

struct OutputPaths {
    std::string keyword_txt;
    std::string keyword_json;
    std::string analysis_txt;
    std::string draft_json;
    std::string main_copy;     // the NSO as read, kept for Ghidra / PC tools
};

struct Outcome {
    NsoDecompressResult nso;
    ScanResult scan;
    Analysis analysis;
    OutputPaths paths;
    hook::Result hook;         // hook.ok: a patch that passed its checks can be installed
    bool hook_tried = false;
    std::string hook_why;      // why no hook was tried ("" when one was)
    std::string package;       // hooks/<TID>
    std::string tid, game;     // what hook::install needs
    std::string error_stage, error;
};

using ProgressFn = std::function<void(int stage, int stages, const std::string& title, const std::string& detail, double p)>;

// False: out.error_stage / out.error. A game without a possible hook is not an error (out.hook.ok is false).
bool analyzeGame(const GameTarget& target, const std::vector<std::string>& keywords, bool applet_mode,
                 const ProgressFn& progress, Outcome& out);

} // namespace scout
