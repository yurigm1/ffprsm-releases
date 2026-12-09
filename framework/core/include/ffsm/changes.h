// SPDX-License-Identifier: MIT
// Human-readable difference between a save and its edited copy (shown to the user and written to the history).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ffsm {

struct Change {
    std::string label;   // "Gil", "Rain level", "Item (Potion)"
    std::string before;  // "6.589"
    std::string after;   // "9.999.999"
    // How the short pending summary counts this row ("Gil, 2 characters, 37 items"):
    //   "noun|nouns"  counted under that noun ("item|items", "character|characters")
    //   "Gil"         (no '|') named once, however many rows have it
    //   ""            counted as "other change(s)"
    std::string kind{};  // (default member initializer: {label, before, after} stays a warning-free aggregate)
    int count = 1;       // values this row stands for (an aggregated row "Items added (x37)" has 37)
};

// "Gil, 2 characters, 37 items, 1 other change" (in order of first appearance), "none" when empty.
std::string pending_summary(const std::vector<Change>& ch);
// Keeps at most `max_rows` rows of each counted kind: the rest of that kind becomes one row "<Nouns> changed (xN)" whose
// count is the sum (long lists stay readable; FFXSM's "Items added (x37)").
void collapse_changes(std::vector<Change>& ch, size_t max_rows = 8);

// describe_changes() (the game's describers) is declared in ffsm/game.h.

std::string format_change(const Change& c);  // "Gil: 6.589 > 9.999.999"

std::string group_digits(unsigned long long v, char sep = '.');  // 6911786 -> "6.911.786"

// Lenient number parser for typed text: digits with optional '.', ',' or space separators ("9.999.999", "9,999,999").
bool parse_amount(const std::string& text, unsigned long long& out);

}  // namespace ffsm
