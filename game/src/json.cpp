// SPDX-License-Identifier: MIT
#include "game/json.h"

#include <cstdio>
#include <cstdlib>

namespace ffpr {

const JVal* JVal::get(const std::string& key) const {
    if (type != Obj) return nullptr;
    for (size_t i = 0; i < keys.size(); ++i)
        if (keys[i] == key) return &items[i];
    return nullptr;
}
JVal* JVal::get(const std::string& key) {
    return const_cast<JVal*>(static_cast<const JVal*>(this)->get(key));
}
int64_t JVal::as_int(int64_t fallback) const {
    if (type != Num) return fallback;
    return static_cast<int64_t>(std::strtod(s.c_str(), nullptr));
}
double JVal::as_double(double fallback) const { return type == Num ? std::strtod(s.c_str(), nullptr) : fallback; }

namespace {

struct Parser {
    const std::string& t;
    size_t p = 0;
    std::string err;
    int depth = 0;
    explicit Parser(const std::string& text) : t(text) {}

    bool fail(const char* m) { if (err.empty()) err = std::string(m) + " at " + std::to_string(p); return false; }
    void ws() { while (p < t.size() && (t[p] == ' ' || t[p] == '\t' || t[p] == '\n' || t[p] == '\r')) ++p; }
    static void put_utf8(std::string& o, uint32_t c) {
        if (c < 0x80) o += static_cast<char>(c);
        else if (c < 0x800) { o += static_cast<char>(0xC0 | (c >> 6)); o += static_cast<char>(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { o += static_cast<char>(0xE0 | (c >> 12)); o += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); o += static_cast<char>(0x80 | (c & 0x3F)); }
        else { o += static_cast<char>(0xF0 | (c >> 18)); o += static_cast<char>(0x80 | ((c >> 12) & 0x3F)); o += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); o += static_cast<char>(0x80 | (c & 0x3F)); }
    }
    bool hex4(uint32_t& v) {
        if (p + 4 > t.size()) return fail("short \\u escape");
        v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = t[p++];
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return fail("bad \\u escape");
            v = v * 16 + static_cast<uint32_t>(d);
        }
        return true;
    }
    bool str(std::string& o) {
        if (p >= t.size() || t[p] != '"') return fail("string expected");
        ++p;
        while (p < t.size()) {
            const char c = t[p++];
            if (c == '"') return true;
            if (c != '\\') { o += c; continue; }
            if (p >= t.size()) break;
            const char e = t[p++];
            switch (e) {
                case '"': o += '"'; break;
                case '\\': o += '\\'; break;
                case '/': o += '/'; break;
                case 'b': o += '\b'; break;
                case 'f': o += '\f'; break;
                case 'n': o += '\n'; break;
                case 'r': o += '\r'; break;
                case 't': o += '\t'; break;
                case 'u': {
                    uint32_t u;
                    if (!hex4(u)) return false;
                    if (u >= 0xD800 && u < 0xDC00 && p + 1 < t.size() && t[p] == '\\' && t[p + 1] == 'u') {
                        const size_t save = p;
                        p += 2;
                        uint32_t lo;
                        if (!hex4(lo)) return false;
                        if (lo >= 0xDC00 && lo < 0xE000) u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
                        else p = save;
                    }
                    put_utf8(o, u);
                    break;
                }
                default: return fail("bad escape");
            }
        }
        return fail("unterminated string");
    }
    bool value(JVal& v) {
        ws();
        if (p >= t.size()) return fail("unexpected end");
        const char c = t[p];
        if (c == '{' || c == '[') {
            if (++depth > 64) return fail("nesting too deep");
            const bool obj = c == '{';
            v.type = obj ? JVal::Obj : JVal::Arr;
            ++p;
            ws();
            if (p < t.size() && t[p] == (obj ? '}' : ']')) { ++p; --depth; return true; }
            while (true) {
                if (obj) {
                    ws();
                    std::string k;
                    if (!str(k)) return false;
                    ws();
                    if (p >= t.size() || t[p++] != ':') return fail("':' expected");
                    v.keys.push_back(std::move(k));
                }
                v.items.emplace_back();
                if (!value(v.items.back())) return false;
                ws();
                if (p >= t.size()) return fail("unexpected end");
                const char d = t[p++];
                if (d == ',') continue;
                if (d == (obj ? '}' : ']')) break;
                return fail("',' expected");
            }
            --depth;
            return true;
        }
        if (c == '"') { v.type = JVal::Str; return str(v.s); }
        if (t.compare(p, 4, "true") == 0) { v.type = JVal::Bool; v.b = true; p += 4; return true; }
        if (t.compare(p, 5, "false") == 0) { v.type = JVal::Bool; v.b = false; p += 5; return true; }
        if (t.compare(p, 4, "null") == 0) { v.type = JVal::Null; p += 4; return true; }
        const size_t b = p;
        while (p < t.size() && ((t[p] >= '0' && t[p] <= '9') || t[p] == '-' || t[p] == '+' || t[p] == '.' || t[p] == 'e' || t[p] == 'E')) ++p;
        if (p == b) return fail("value expected");
        v.type = JVal::Num;
        v.s = t.substr(b, p - b);
        return true;
    }
};

void dump_str(const std::string& s, std::string& o) {
    o += '"';
    for (const char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\b': o += "\\b"; break;
            case '\f': o += "\\f"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
                else o += ch;
        }
    }
    o += '"';
}

void dump(const JVal& v, std::string& o) {
    switch (v.type) {
        case JVal::Null: o += "null"; break;
        case JVal::Bool: o += v.b ? "true" : "false"; break;
        case JVal::Num: o += v.s; break;
        case JVal::Str: dump_str(v.s, o); break;
        case JVal::Arr:
            o += '[';
            for (size_t i = 0; i < v.items.size(); ++i) { if (i) o += ','; dump(v.items[i], o); }
            o += ']';
            break;
        case JVal::Obj:
            o += '{';
            for (size_t i = 0; i < v.items.size(); ++i) { if (i) o += ','; dump_str(v.keys[i], o); o += ':'; dump(v.items[i], o); }
            o += '}';
            break;
    }
}

}  // namespace

bool json_parse(const std::string& text, JVal& out, std::string& err) {
    Parser ps(text);
    out = JVal();
    if (!ps.value(out)) { err = ps.err; return false; }
    ps.ws();
    if (ps.p != text.size()) { err = "trailing data at " + std::to_string(ps.p); return false; }
    return true;
}

std::string json_dump(const JVal& v) {
    std::string o;
    dump(v, o);
    return o;
}

}  // namespace ffpr
