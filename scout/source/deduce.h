#pragma once

// Names for achievements the game only knows by number (SetProgress(int trophyId)): deduced from what the code does
// around each unlock and from the texts of the PC list.
//   1. findClues(): every place that passes a constant number to the hooked method, with the names of the functions
//      around it and the numbers it compares with: "if (GetPlatesWashed() >= 300) Unlock(21)".
//   2. names(): those words and numbers against each entry's id, name and description. When several places agree on one
//      shift between the numbers and the list's order (and hardly any disagrees), the order is proven and names the
//      rest too. Else only the entries that fit one place far better than any other.
// Nothing is named on the order alone. Portable (no libnx), tests/deduce_test.cpp.
#include "analyzer.h"
#include "types.h"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace deduce {

struct Method {
    u64 at = 0;     // its code
    u32 index = 0;  // for nameOf, asked only for the few that matter: a game has 100,000
};
using NameOf = std::function<std::string(u32)>;   // "Game.WashingStation.Update"

struct Clue {
    long long value = 0;               // the number passed
    std::vector<std::string> texts;    // functions around it
    std::vector<long long> numbers;    // constants compared or used there, 10 and up
};

// targets: {address, register of the number} of the hooked methods. Functions that only hand their own parameter on to one
// are followed (3 levels). mem: the image, text at text_off.
std::vector<Clue> findClues(const std::vector<u8>& mem, u64 text_off, u64 text_size, std::vector<Method> methods,
                            const NameOf& nameOf, const std::vector<std::pair<u64, u32>>& targets, std::vector<std::string>& log);

// For each value the index of its entry in ref, or -1. how: what it rests on, for the log ("" = nothing named).
std::vector<int> names(const std::vector<RefAchievement>& ref, const std::vector<long long>& values,
                       const std::vector<Clue>& clues, std::string& how);

// The order as a suggestion, once the player linked some: known = {number, index in the list}. agree / against: how many follow
// the shift most of them have. With none known, shift 0.
struct Order {
    long long shift = 0;   // number = index + shift
    size_t agree = 0, against = 0;
};
Order orderOf(const std::vector<std::pair<long long, int>>& known);

} // namespace deduce
