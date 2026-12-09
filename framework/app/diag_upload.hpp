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
};
// Multi-title projects: adds the saves of every game (or those cfg.diag_save_titles lists) of `user` to opt.saves as
// "saves/<TITLE_ID>/<file>" and fills opt.title_saves (included counts, skipped games with the reason). Each title is opened with
// platform::open_save_for_title and closed again; project::active_title is never touched. Call it on the thread that owns the save
// mount (the UI thread) before starting the upload thread. Single-title projects: does nothing.
void collect_diag_title_saves(const platform::User& user, const Config& cfg, DiagOptions& opt);
bool run_diag_upload(std::string& result, const DiagOptions& opt = {});

// Read-only credentials check (repo, branch and token can be read). Write access is only found out at upload.
bool run_credentials_check(std::string& result);

// Short description of what would be sent / what is missing (for the UI).
std::string diag_upload_status();

}  // namespace ffsm
