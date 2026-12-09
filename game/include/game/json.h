// SPDX-License-Identifier: MIT
// Small JSON tree for the Pixel Remaster saves. It keeps object key order and the exact text of every number, and writes the
// compact form the game writes (no spaces, only `"` `\` and control characters escaped, UTF-8 kept), so that parse + dump of an
// unedited file is identical (checked on every fixture). Copyable.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ffpr {

struct JVal {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool b = false;
    std::string s;                 // Str: the decoded UTF-8 text; Num: the number exactly as written
    std::vector<std::string> keys; // Obj only (parallel to `items`)
    std::vector<JVal> items;       // Arr elements / Obj values

    bool is_obj() const { return type == Obj; }
    bool is_str() const { return type == Str; }
    const JVal* get(const std::string& key) const;  // Obj member or nullptr
    JVal* get(const std::string& key);
    int64_t as_int(int64_t fallback = 0) const;     // Num: integer part ("12.0" -> 12); other types: fallback
    double as_double(double fallback = 0) const;
    static JVal number(const std::string& raw) { JVal v; v.type = Num; v.s = raw; return v; }
    static JVal string(const std::string& text) { JVal v; v.type = Str; v.s = text; return v; }
};

bool json_parse(const std::string& text, JVal& out, std::string& err);  // whole text, trailing blanks allowed
std::string json_dump(const JVal& v);

}  // namespace ffpr
