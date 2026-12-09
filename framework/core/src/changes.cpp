// SPDX-License-Identifier: MIT
#include "ffsm/changes.h"

#include <algorithm>
#include <cctype>
#include <utility>

#include "ffsm/game.h"

namespace ffsm {
std::string group_digits(unsigned long long v, char sep) {
    std::string s = std::to_string(v), out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i && (s.size() - i) % 3 == 0) out += sep;
        out += s[i];
    }
    return out;
}

bool parse_amount(const std::string& text, unsigned long long& out) {
    unsigned long long v = 0;
    bool any = false;
    for (unsigned char c : text) {
        if (c == '.' || c == ',' || c == ' ' || c == '\t') continue;
        if (!std::isdigit(c)) return false;
        if (v > (~0ULL - 9) / 10) return false;  // overflow
        v = v * 10 + (c - '0');
        any = true;
    }
    if (!any) return false;
    out = v;
    return true;
}

namespace {
std::vector<std::pair<int, DescribeFn>>& describers() {
    static std::vector<std::pair<int, DescribeFn>> v;  // filled by static registrars before main()
    return v;
}
}  // namespace

DescribeRegistrar::DescribeRegistrar(int order, DescribeFn fn) { describers().push_back({order, fn}); }

std::string slot_label(const std::string& file, const std::vector<uint8_t>& data) { return slot_label(game::inspect(file, data), file); }

namespace {
std::vector<RetargetFn>& retargeters() {
    static std::vector<RetargetFn> v;
    return v;
}
}  // namespace
RetargetRegistrar::RetargetRegistrar(RetargetFn fn) { retargeters().push_back(fn); }
bool retarget_for_slot(const std::string& target_name, std::vector<uint8_t>& file) {
    for (RetargetFn fn : retargeters())
        if (!fn(target_name, file)) return false;
    return true;
}

std::vector<Change> describe_changes(const game::Doc& before, const game::Doc& after) {
    auto list = describers();
    std::stable_sort(list.begin(), list.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    std::vector<Change> out;
    for (const auto& d : list) d.second(before, after, out);
    return out;
}

std::vector<Change> describe_file_changes(const std::string& name, const std::vector<uint8_t>& before, const std::vector<uint8_t>& after) {
    game::Doc a, b;
    std::string err;
    if (!game::doc_open(name, before, a, err) || !game::doc_open(name, after, b, err)) return {};
    return describe_changes(a, b);
}

std::string pending_summary(const std::vector<Change>& ch) {
    if (ch.empty()) return "none";
    struct Group { std::string kind; int n = 0; };
    std::vector<Group> groups;
    for (const auto& c : ch) {
        const std::string k = c.kind;
        auto it = std::find_if(groups.begin(), groups.end(), [&](const Group& g) { return g.kind == k; });
        if (it == groups.end()) { groups.push_back({k, 0}); it = groups.end() - 1; }
        it->n += c.count > 0 ? c.count : 1;
    }
    std::string out, other;
    for (const auto& g : groups) {
        std::string part;
        const size_t bar = g.kind.find('|');
        if (g.kind.empty()) { other = std::to_string(g.n) + (g.n == 1 ? " other change" : " other changes"); continue; }
        if (bar == std::string::npos) part = g.kind;
        else part = std::to_string(g.n) + " " + (g.n == 1 ? g.kind.substr(0, bar) : g.kind.substr(bar + 1));
        out += (out.empty() ? "" : ", ") + part;
    }
    if (!other.empty()) out += (out.empty() ? "" : ", ") + other;
    return out;
}

void collapse_changes(std::vector<Change>& ch, size_t max_rows) {
    std::vector<Change> out;
    std::vector<std::string> seen;
    for (const auto& c : ch) {
        const size_t bar = c.kind.find('|');
        if (bar == std::string::npos) { out.push_back(c); continue; }
        size_t n = 0;
        for (const auto& x : ch) n += x.kind == c.kind;
        if (n <= max_rows) { out.push_back(c); continue; }
        if (std::find(seen.begin(), seen.end(), c.kind) != seen.end()) continue;
        seen.push_back(c.kind);
        int total = 0;
        for (const auto& x : ch) if (x.kind == c.kind) total += x.count > 0 ? x.count : 1;
        std::string plural = c.kind.substr(bar + 1);
        if (!plural.empty()) plural[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(plural[0])));
        out.push_back({plural + " changed (x" + std::to_string(total) + ")", "", "see the list", c.kind, total});
    }
    ch.swap(out);
}

std::string format_change(const Change& c) { return c.label + ": " + c.before + " > " + c.after; }

}  // namespace ffsm
