// SPDX-License-Identifier: MIT
#include "ffsm/config.h"

#include "ffsm/project.h"
#include "ffsm/relay.h"

#include <cctype>
#include <cstdlib>
#include <map>
#include <set>
#include <vector>

namespace ffsm {
namespace {

std::string lower(const std::string& in) {
    std::string v;
    for (unsigned char ch : in) v += static_cast<char>(std::tolower(ch));
    return v;
}
bool title_matches(const project::Title& t, const std::string& entry) {
    const std::string e = lower(entry);
    return e == lower(t.short_name) || e == lower(t.name) || e == lower(t.id);
}

struct P {
    const std::string& s;
    size_t i = 0;
    void ws() { while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i; }
    bool eat(char c) { ws(); if (i < s.size() && s[i] == c) { ++i; return true; } return false; }
    bool str(std::string& out) {
        ws();
        if (i >= s.size() || s[i] != '"') return false;
        ++i;
        out.clear();
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c == '\\') {
                if (i >= s.size()) return false;
                char e = s[i++];
                switch (e) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case '"': case '\\': case '/': out += e; break;
                    default: return false;  // \uXXXX etc. not needed for our keys/values
                }
            } else {
                out += c;
            }
        }
        if (i >= s.size()) return false;
        ++i;
        return true;
    }
    void skip_value() {  // number / true / false / null, or a whole [..] / {..} (nested, strings respected)
        ws();
        if (i < s.size() && (s[i] == '[' || s[i] == '{')) {
            int depth = 0;
            bool in_str = false;
            while (i < s.size()) {
                const char c = s[i++];
                if (in_str) {
                    if (c == '\\' && i < s.size()) ++i;
                    else if (c == '"') in_str = false;
                    continue;
                }
                if (c == '"') in_str = true;
                else if (c == '[' || c == '{') ++depth;
                else if ((c == ']' || c == '}') && --depth == 0) return;
            }
            return;
        }
        while (i < s.size() && s[i] != ',' && s[i] != '}') ++i;
    }
};

}  // namespace

bool parse_config(const std::string& json, Config& out, std::string& err) {
    P p{json};
    std::map<std::string, std::string> kv;
    std::set<std::string> nonstring;
    if (!p.eat('{')) { err = "config.json: expected '{'"; return false; }
    if (!p.eat('}')) {
        for (;;) {
            std::string k, v;
            if (!p.str(k)) { err = "config.json: expected a quoted key"; return false; }
            if (!p.eat(':')) { err = "config.json: expected ':' after \"" + k + "\""; return false; }
            p.ws();
            if (p.i < json.size() && json[p.i] == '"') {
                if (!p.str(v)) { err = "config.json: bad string for \"" + k + "\""; return false; }
                kv[k] = v;
            } else {
                size_t b = p.i;
                p.skip_value();
                std::string raw = json.substr(b, p.i - b);
                while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back()))) raw.pop_back();
                kv[k] = raw;  // true / false / 1 / 0 for the flag keys (other keys ignore a non-string value)
                nonstring.insert(k);
            }
            if (p.eat(',')) continue;
            if (p.eat('}')) break;
            err = "config.json: expected ',' or '}'";
            return false;
        }
    }
    Config c;
    auto get = [&](const char* k, std::string& dst) { auto it = kv.find(k); if (it != kv.end() && !it->second.empty() && !nonstring.count(k)) dst = it->second; };
    get("github_repo", c.github_repo);
    get("github_token", c.github_token);
    get("branch", c.branch);
    get("inbox_dir", c.inbox_dir);
    get("author_name", c.author_name);
    get("author_email", c.author_email);
    get("api_base", c.api_base);
    get("diag_contact_email", c.diag_contact_email);
    get("diag_relay_url", c.diag_relay_url);
    get("diag_relay_signature", c.diag_relay_signature);
    c.diag_contact_email = strip_header_text(c.diag_contact_email, 200);
    if (!c.diag_contact_email.empty() && !valid_contact_email(c.diag_contact_email)) {
        c.warnings.push_back("diag_contact_email is not a valid e-mail address: ignored");
        c.diag_contact_email.clear();
    }
    if (!c.diag_relay_url.empty() && !relay_url_ok(c.diag_relay_url)) {
        c.warnings.push_back("diag_relay_url must start with https://: using the default relay");
        c.diag_relay_url.clear();
    }
    c.diag_relay_signature = strip_header_text(c.diag_relay_signature, 128);
    while (!c.api_base.empty() && c.api_base.back() == '/') c.api_base.pop_back();
    while (!c.inbox_dir.empty() && c.inbox_dir.back() == '/') c.inbox_dir.pop_back();

    auto al = kv.find("diag_include_album");  // true / 1 / "true" / "1" (anything else = false)
    if (al != kv.end()) {
        std::string v;
        for (unsigned char ch : al->second) v += static_cast<char>(std::tolower(ch));
        c.diag_include_album = v == "true" || v == "1" || v == "yes";
    }

    auto cs = kv.find("diag_include_cur_saves");
    if (cs != kv.end()) {
        std::string v;
        for (unsigned char ch : cs->second) v += static_cast<char>(std::tolower(ch));
        c.diag_include_cur_saves = v == "true" || v == "1" || v == "yes";
    }
    auto ac = kv.find("diag_include_album_count");  // 1..30; anything else keeps the default (6)
    if (ac != kv.end()) {
        char* end = nullptr;
        long n = std::strtol(ac->second.c_str(), &end, 10);
        if (end && *end == 0 && !ac->second.empty()) c.diag_include_album_count = n < 1 ? 1 : n > kMaxAlbumCount ? kMaxAlbumCount : static_cast<int>(n);
    }

    auto dt = kv.find("diag_save_titles");  // "all" | ["FF I", "FF VI"] | []
    if (dt != kv.end()) {
        const std::string& raw = dt->second;
        if (!nonstring.count("diag_save_titles")) {
            if (lower(raw) != "all")
                c.warnings.push_back("diag_save_titles \"" + raw + "\" is not valid (use \"all\" or a list like [\"FF I\", \"FF VI\"]): sending every game's saves");
        } else if (!raw.empty() && raw[0] == '[') {
            P q{raw};
            q.eat('[');
            std::vector<std::string> list;
            bool ok = true;
            if (!q.eat(']')) {
                for (;;) {
                    q.ws();
                    std::string v;
                    if (q.i >= raw.size() || raw[q.i] != '"' || !q.str(v)) { ok = false; break; }
                    list.push_back(v);
                    if (q.eat(',')) continue;
                    if (q.eat(']')) break;
                    ok = false;
                    break;
                }
            }
            if (!ok) {
                c.warnings.push_back("diag_save_titles must be a list of quoted game names (like [\"FF I\", \"FF VI\"]): sending every game's saves");
            } else {
                c.diag_save_titles_all = false;
                c.diag_save_titles = list;
                for (const auto& e : list) {
                    bool known = false;
                    for (const auto& t : project::titles()) known = known || title_matches(t, e);
                    if (!known) c.warnings.push_back("diag_save_titles: \"" + e + "\" matches no game (use a short name, a full name or a title id)");
                }
            }
        } else {
            c.warnings.push_back("diag_save_titles must be \"all\" or a list of quoted game names: sending every game's saves");
        }
    }

    auto m = kv.find("save_mode");
    if (m != kv.end()) {
        std::string v;
        for (unsigned char ch : m->second) v += static_cast<char>(std::tolower(ch));
        if (v == "safe" || v == "override" || v == "append") {
            c.save_mode = v == "safe" ? SaveMode::Safe : v == "override" ? SaveMode::Override : SaveMode::Append;
            c.save_mode_set = true;
        } else c.warnings.push_back("save_mode \"" + m->second + "\" is not valid (use safe, override or append): using safe");
    } else if (json.find("\"save_mode\"") != std::string::npos) {
        c.warnings.push_back("save_mode must be a quoted text value (safe, override or append): using safe");
    }
    out = c;
    return true;
}

const char* save_mode_name(SaveMode m) {
    return m == SaveMode::Override ? "override" : m == SaveMode::Append ? "append" : "safe";
}

std::vector<int> diag_save_title_indexes(const Config& cfg) {
    std::vector<int> out;
    const auto& ts = project::titles();
    for (size_t i = 0; i < ts.size(); ++i) {
        bool take = cfg.diag_save_titles_all;
        for (const auto& e : cfg.diag_save_titles) take = take || title_matches(ts[i], e);
        if (take) out.push_back(static_cast<int>(i));
    }
    return out;
}

std::string Config::relay_url() const { return diag_relay_url.empty() ? std::string(project::kDiagRelayUrl) : diag_relay_url; }
std::string Config::relay_signature() const { return diag_relay_signature.empty() ? std::string(project::kDiagRelaySignature) : diag_relay_signature; }

bool Config::upload_ready() const { return upload_missing().empty(); }

std::string Config::upload_missing() const {
    std::string out;
    if (github_repo.find('/') == std::string::npos || github_repo.size() < 3)
        out += github_repo.empty() ? "github_repo" : "github_repo (must look like owner/name)";
    if (github_token.empty()) out += std::string(out.empty() ? "" : ", ") + "github_token";
    // uploads go to a side branch (default "inbox"), never to the code: refuse the usual default branch names
    if (branch.empty() || branch == "main" || branch == "master")
        out += std::string(out.empty() ? "" : ", ") + "branch (must not be main or master; use inbox)";
    return out;
}

bool set_save_mode_in_json(const std::string& json, SaveMode m, std::string& out, std::string& err) {
    return set_key_in_json(json, "save_mode", std::string("\"") + save_mode_name(m) + "\"", out, err);
}

bool set_key_in_json(const std::string& json, const std::string& key, const std::string& value, std::string& out, std::string& err) {
    size_t b = 0;
    while (b < json.size() && std::isspace(static_cast<unsigned char>(json[b]))) ++b;
    if (b == json.size()) {  // empty / blank file: write a minimal one
        out = "{\n  \"" + key + "\": " + value + "\n}\n";
        return true;
    }
    Config probe;
    if (!parse_config(json, probe, err)) { err = "config.json is not valid JSON (" + err + "); fix or delete it first"; return false; }

    // Walk the top-level object and note where every "save_mode" value sits.
    P p{json};
    std::vector<std::pair<size_t, size_t>> spans;  // [begin, end) of each save_mode value
    p.ws();
    const size_t open = p.i;  // the '{'
    ++p.i;
    size_t close = 0;
    bool any_key = false;
    p.ws();
    if (p.i < json.size() && json[p.i] == '}') {
        close = p.i;
    } else {
        for (;;) {
            std::string k;
            if (!p.str(k)) { err = "config.json: unexpected content"; return false; }
            any_key = true;
            p.ws();
            if (p.i >= json.size() || json[p.i] != ':') { err = "config.json: unexpected content"; return false; }
            ++p.i;
            p.ws();
            const size_t vb = p.i;
            size_t ve;
            if (p.i < json.size() && json[p.i] == '"') {
                std::string tmp;
                if (!p.str(tmp)) { err = "config.json: unexpected content"; return false; }
                ve = p.i;
            } else {
                p.skip_value();
                ve = p.i;
                while (ve > vb && std::isspace(static_cast<unsigned char>(json[ve - 1]))) --ve;
            }
            if (k == key) spans.push_back({vb, ve});
            p.ws();
            if (p.i < json.size() && json[p.i] == ',') { ++p.i; p.ws(); continue; }
            close = p.i;
            break;
        }
    }

    std::string r = json;
    if (!spans.empty()) {
        for (size_t n = spans.size(); n-- > 0;) r.replace(spans[n].first, spans[n].second - spans[n].first, value);
    } else if (any_key) {
        r.insert(open + 1, "\n  \"" + key + "\": " + value + ",");
    } else {
        r.replace(open, close - open + 1, "{\n  \"" + key + "\": " + value + "\n}");
    }
    out = r;
    return true;
}

}  // namespace ffsm
