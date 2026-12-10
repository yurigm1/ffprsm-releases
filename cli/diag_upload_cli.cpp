// SPDX-License-Identifier: MIT
// Runs the same upload the app does, on the PC (reads ./pc_sdmc/). Used by scripts/test-upload.sh.
//   diag_upload_cli            reports + log only
//   diag_upload_cli --saves    plus the save files like the "Include my current saves" toggle (saves/<file>, or saves/<TITLE_ID>/<file>
//                              for every game of a multi-title project, as config.json's diag_save_titles says); FFSM_SAVES_DIR = the saves
//   diag_upload_cli --sd       save the zip to <app dir>/diagnostics/ instead of sending it (save_diag_to_sd)
//   diag_upload_cli --status   print the "Supported Titles Status" section (collect_game_status) and exit
// Safety: without github_repo + github_token the report goes to the relay; this tool refuses any relay that is not a local http:// one
// (config.json diag_relay_url, e.g. tests/fake_relay.py): a test must never upload to the live service.
#include <cstdio>
#include <cstring>
#include <string>

#include "config_file.hpp"
#include "diag_upload.hpp"
#include "ffsm/platform.h"
#include "ffsm/project.h"

int main(int argc, char** argv) {
    ffsm::DiagOptions opt;
    const bool want_sd = argc > 1 && std::strcmp(argv[1], "--sd") == 0;
    const bool want_status = argc > 1 && std::strcmp(argv[1], "--status") == 0;
    if (want_status) {
        std::vector<ffsm::platform::User> users;
        const bool have = ffsm::platform::list_users(users) && !users.empty();
        std::printf("%s", ffsm::collect_game_status(have ? &users[0] : nullptr).c_str());
        return 0;
    }
    {
        const ffsm::Config c = load_config_file().cfg;
        if (!c.use_github() && !want_sd && c.relay_url().compare(0, 7, "http://") != 0) {
            std::printf("FAILED: refusing to use the live relay from a test tool: set diag_relay_url to a local fake relay in config.json\n");
            return 2;
        }
    }
    if (argc > 1 && std::strcmp(argv[1], "--saves") == 0) {
        std::vector<ffsm::platform::User> users;
        if (!ffsm::platform::list_users(users) || users.empty()) { std::printf("FAILED: no user\n"); return 1; }
        if (ffsm::project::multi_title()) {
            ffsm::collect_diag_title_saves(users[0], load_config_file().cfg, opt);
        } else {
            std::string err;
            std::vector<ffsm::platform::File> files;
            if (ffsm::platform::open_save(users[0], err)) {
                ffsm::platform::read_all_files(files);
                ffsm::platform::close_save();
            }
            for (auto& f : files) opt.saves.push_back({ffsm::diag_save_zip_name(false, "", f.name), std::move(f.data)});
        }
    }
    std::string result;
    bool ok = want_sd ? ffsm::save_diag_to_sd(result, opt) : ffsm::run_diag_upload(result, opt);
    std::printf("%s: %s\n", ok ? "OK" : "FAILED", result.c_str());
    return ok ? 0 : 1;
}
