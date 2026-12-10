// SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <vector>

#include "ffsm/config.h"
#include "ffsm/diag.h"
#include "ffsm/platform.h"

namespace ffsm {

// Reads config.json, bundles crash/fatal reports + the app log and uploads the zip to the repo's inbox.
// Returns true on success; result is a one-line message for the user either way. Safe to call from a thread.
struct DiagOptions {
    bool album = false;                          // add the newest album screenshots
    int album_count = 6;
    std::vector<DiagFile> saves;                 // current save files to add (collected on the UI thread), empty = none
    std::vector<DiagTitleSaves> title_saves;     // multi-title projects: per game what was included / skipped (for info.txt)
    std::string game_status;                     // collect_game_status() text (collected on the UI thread); empty = collected without save info
};
// info.txt section "Supported Titles Status": for every title of project.conf TITLES (or TITLE_ID): base installed + storage, update title id
// (base|0x800) + version, add-on content, save data present. Installed info comes from platform::query_title_install; the save check opens
// the title's save for `user` (so call it on the thread that owns the save mount, the UI thread, like collect_diag_title_saves), user == nullptr
// skips it ("unknown"). A failing query prints "unknown": this function never fails and never aborts the diagnostics.
// SaveHint: for a caller that already has the save loaded (the UI in a single-title project) and must not mount it a second time:
// used when user == nullptr; known with files == 0 means "no save data".
struct SaveHint {
    bool known = false;
    size_t files = 0, bytes = 0;
};
std::string collect_game_status(const platform::User* user, const SaveHint& loaded = {});
// Multi-title projects: adds the saves of every game (or those cfg.diag_save_titles lists) of `user` to opt.saves as
// "saves/<TITLE_ID>/<file>" and fills opt.title_saves (included counts, skipped games with the reason). Each title is opened with
// platform::open_save_for_title and closed again; project::active_title is never touched. Call it on the thread that owns the save
// mount (the UI thread) before starting the upload thread. Single-title projects: does nothing.
void collect_diag_title_saves(const platform::User& user, const Config& cfg, DiagOptions& opt);

// "Send diagnostics". Target: the developer GitHub flow when config.json has BOTH github_repo and github_token (commit to the inbox
// branch, unchanged), otherwise the public relay (HTTPS POST, project.conf DIAG_RELAY_URL / config.json diag_relay_url). On the relay path a zip
// of 25 MB or more is retried without the optional screenshots/saves, and when it still does not fit, or the relay does not take it
// (network down, 4xx/5xx), the zip is saved to the SD card instead (*saved_to_sd = true, result names the path and says to attach it to an
// issue). Returns true only when the report was SENT. Safe to call from a thread.
bool run_diag_upload(std::string& result, const DiagOptions& opt = {}, bool* saved_to_sd = nullptr);

// "Save diagnostics to SD": writes diag-<date>-<version>.zip to <app dir>/diagnostics/ (sdmc:/switch/ffsm/<APP_ID>/diagnostics/; PC: pc_sdmc/...),
// never uploads. result = the path and where to attach it.
bool save_diag_to_sd(std::string& result, const DiagOptions& opt = {});

// One line for the Diagnostics tab: where "Send" goes ("the maintainer's relay service (host)" or "GitHub repo X (developer config)").
std::string diag_target_line();

// Read-only credentials check (repo, branch and token can be read). Write access is only found out at upload. Relay target: nothing to check (true).
bool run_credentials_check(std::string& result);

// Short description of what would be sent / what is missing (for the UI).
std::string diag_upload_status();

}  // namespace ffsm
