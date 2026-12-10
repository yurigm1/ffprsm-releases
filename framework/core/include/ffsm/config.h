// SPDX-License-Identifier: MIT
// config.json (sdmc:/switch/ffsm/<app id>/config.json). Flat JSON object of strings; every key is optional.
//   save_mode       "safe" (default) | "override" | "append"        -> how edits are saved
//   github_repo     "owner/name"        (these two are the only ones the Diagnostics upload needs)
//   github_token    fine-grained token
//   diag_include_album  true/1 or false/0 (default false): the Diagnostics screen starts with "send screenshots" on
//   diag_include_album_count  how many screenshots (1-30, default 6)
//   diag_include_cur_saves    true/1 or false/0 (default false): also send the current user's save files
//   diag_save_titles  multi-title projects only (project.conf TITLES): which games' saves "Include my current saves" sends. "all" (default,
//                     also when the key is absent) or a JSON list of games, each a short name, a full name or a title id, e.g. ["FF I","FF VI"];
//                     [] sends no saves. An entry that matches no game is reported as a warning.
//   diag_contact_email  optional e-mail for follow-up on a report (default empty): written into info.txt and sent as X-Report-Email
//   diag_relay_url, diag_relay_signature  override project.conf DIAG_RELAY_URL / DIAG_RELAY_SIGNATURE (https:// only, http:// for loopback tests)
//   Send diagnostics goes to the relay unless BOTH github_repo and github_token are set (then the developer GitHub flow runs).
//   branch, inbox_dir, author_name, author_email, api_base         -> upload details (optional)
#pragma once
#include <string>
#include <vector>

namespace ffsm {

constexpr int kMaxAlbumCount = 30;

enum class SaveMode { Safe, Override, Append };
const char* save_mode_name(SaveMode m);

struct Config {
    SaveMode save_mode = SaveMode::Safe;
    bool save_mode_set = false;  // true when config.json contained a valid save_mode
    bool diag_include_album = false;
    int diag_include_album_count = 6;
    bool diag_include_cur_saves = false;
    bool diag_save_titles_all = true;            // "all" or absent
    std::vector<std::string> diag_save_titles;   // used when diag_save_titles_all is false (may be empty = none)
    std::string diag_contact_email;  // valid e-mail or empty (an invalid value is dropped with a warning)
    std::string diag_relay_url;        // empty = project default
    std::string diag_relay_signature;  // empty = project default
    std::string github_repo;
    std::string github_token;
    std::string branch = "inbox";  // never "main": uploads must not touch the code branch
    std::string inbox_dir = "inbox";
    std::string author_name;   // optional: commit author/committer, so the token owner's private data is not used
    std::string author_email;
    std::string api_base = "https://api.github.com";  // overridable for tests
    std::vector<std::string> warnings;                 // e.g. unknown save_mode value (falls back to safe)

    // true = the developer flow (commit to the inbox branch): github_repo AND github_token are both given. Otherwise the relay is used.
    bool use_github() const { return !github_repo.empty() && !github_token.empty(); }
    std::string relay_url() const;        // diag_relay_url or the project default
    std::string relay_signature() const;  // diag_relay_signature or the project default

    // The GitHub upload needs a repo ("owner/name") and a token; save_mode plays no part.
    bool upload_ready() const;
    std::string upload_missing() const;  // "github_repo, github_token" etc.; empty when ready
};

// Indexes into project::titles() of the games whose saves the Diagnostics upload includes (all, or the listed ones in title order;
// entries match the short name, the name or the title id, case-insensitively; unknown entries match nothing).
std::vector<int> diag_save_title_indexes(const Config& cfg);

// Returns false only when the JSON itself is malformed (err says why); a missing or odd key never fails the parse.
// An unknown save_mode falls back to Safe and adds a warning: bad input must never select a write mode.
bool parse_config(const std::string& json, Config& out, std::string& err);

// Returns json with "save_mode" set to m, touching nothing else (keys, order, spacing and the token stay byte-for-byte):
// replaces the value if the key exists, inserts the key if it does not, builds a minimal file for empty input.
// Refuses (false + err) when the existing text is not valid JSON: such a file must be fixed by hand, never overwritten.
bool set_save_mode_in_json(const std::string& json, SaveMode m, std::string& out, std::string& err);

// Same, for any one key: `value` is the raw JSON text ("\"safe\"", "true", "12").
bool set_key_in_json(const std::string& json, const std::string& key, const std::string& value, std::string& out, std::string& err);

}  // namespace ffsm
