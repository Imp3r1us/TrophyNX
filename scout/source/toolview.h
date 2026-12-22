#pragma once

// What the running-game tools show (memory search, live check): pages of rows, drawn by the app. Standard types only,
// so the app can include it without the rest of Scout. Texts are English; `page` and the hints' `id` are translated.
#include <string>
#include <vector>

namespace scout {

enum Key : unsigned { K_A = 1, K_B = 2, K_X = 4, K_Y = 8, K_UP = 16, K_DOWN = 32, K_LEFT = 64, K_RIGHT = 128, K_R = 2048 };

struct Row { std::string text, value; };
struct Hint { std::string button, id; };

struct View {
    std::string page;               // menu, number, cands, chains, achs, rule, message
    std::vector<std::string> top;   // what is being worked on
    std::vector<Row> rows;
    int sel = -1;                   // -1: nothing to select, only text
    std::string msg;                // result of the last action
    std::string digits;             // the number picker: "+0000012.500"
    int caret = 0;                  // the digit Up / Down change
    std::vector<Hint> hints;
};

} // namespace scout
