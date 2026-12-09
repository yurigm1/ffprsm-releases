// SPDX-License-Identifier: MIT
#include "diag_upload.hpp"

#include "config_file.hpp"
#include "ffsm/config.h"
#include "ffsm/diag.h"
#include "ffsm/github.h"
#include "ffsm/platform.h"
#include "ffsm/project.h"
#include "ffsm/zip.h"

namespace ffsm {
namespace {
// The Diagnostics upload needs only github_repo and github_token; save_mode and the other keys play no part.
bool load_upload_config(Config& cfg, std::string& err) {
    LoadedConfig lc = load_config_file();
    if (lc.state != ConfigState::Loaded) { err = lc.note; return false; }
    if (!lc.cfg.upload_ready()) { err = "config.json is missing: " + lc.cfg.upload_missing(); return false; }
    cfg = lc.cfg;
    return true;
}
}  // namespace

bool run_credentials_check(std::string& result) {
    Config cfg;
    if (!load_upload_config(cfg, result)) return false;
    bool ok = github_check_repo(cfg, [](const HttpRequest& r) { return platform::http_request(r); }, result);
    platform::log(std::string("credentials check ") + (ok ? "ok: " : "FAILED: ") + result);
    return ok;
}

// Only reports from the last 24 hours are sent (the Atmosphere folders also hold reports of other homebrew and old days).
static int64_t report_cutoff() {
    int y, mo, d, h, mi, s;
    if (!platform::now_utc_parts(y, mo, d, h, mi, s)) return 0;
    return utc_epoch(y, mo, d, h, mi, s) - 24 * 3600;
}

std::string diag_upload_status() {
    Config cfg;
    std::string err;
    if (!load_upload_config(cfg, err)) return err;
    std::string summary;
    collect_diagnostics(platform::sd_access(), summary, 60, 8u << 20, report_cutoff());
    return "Will upload to " + cfg.github_repo + " (" + cfg.inbox_dir + "/): " + summary + " (reports of the last 24 hours)";
}

void collect_diag_title_saves(const platform::User& user, const Config& cfg, DiagOptions& opt) {
    if (!project::multi_title()) return;
    for (int ti : diag_save_title_indexes(cfg)) {
        const auto& t = project::titles()[static_cast<size_t>(ti)];
        DiagTitleSaves ts;
        ts.title = t.short_name;
        std::vector<platform::File> files;
        std::string err;
        bool ok = platform::open_save_for_title(user, t.id, err);
        if (ok) {
            ok = platform::read_all_files(files);
            platform::close_save();
            if (!ok) err = "could not read the save";
        }
        if (ok) {
            ts.files = files.size();
            for (auto& f : files) opt.saves.push_back({diag_save_zip_name(true, t.id, f.name), std::move(f.data)});
        } else {
            ts.skipped_reason = err.find("no save data") != std::string::npos ? "no save data" : err.substr(0, 60);
        }
        opt.title_saves.push_back(ts);
    }
}

bool run_diag_upload(std::string& result, const DiagOptions& opt) {
    Config cfg;
    if (!load_upload_config(cfg, result)) { platform::log("diag upload: " + result); return false; }

    std::string summary;
    auto files = collect_diagnostics(platform::sd_access(), summary, 60, 8u << 20, report_cutoff());
    if (!opt.saves.empty()) {
        for (const auto& f : opt.saves) files.push_back(f);
        summary += "; " + std::to_string(opt.saves.size()) + " save files";
    }
    if (!opt.title_saves.empty() && opt.saves.empty()) summary += "; no save files";
    if (opt.album) {
        std::string album;
        auto shots = collect_album(platform::sd_access(), album, static_cast<size_t>(opt.album_count), 8u << 20);
        for (auto& f : shots) files.push_back(std::move(f));
        summary += "; " + album;
    }

    int y, mo, d, h, mi, s;
    platform::now_parts(y, mo, d, h, mi, s);
    char local[48], utc[48];
    std::snprintf(local, sizeof(local), "%04d-%02d-%02d %02d:%02d:%02d", y, mo, d, h, mi, s);
    int uy, umo, ud, uh, umi, us;
    if (platform::now_utc_parts(uy, umo, ud, uh, umi, us))
        std::snprintf(utc, sizeof(utc), "%04d-%02d-%02d %02d:%02d:%02d UTC", uy, umo, ud, uh, umi, us);
    else
        std::snprintf(utc, sizeof(utc), "unavailable");
    // Atmosphere crash report names/times and the app log are UTC; the console clock below is local time.
    std::string info = std::string("app version: ") + platform::app_version() + "\n" + platform::system_info() +
                       "created (utc): " + utc + "\ncreated (console local clock): " + local + "\ncontents: " + summary + "\n" +
                       diag_saves_info(opt.title_saves);
    files.insert(files.begin(), {"info.txt", std::vector<uint8_t>(info.begin(), info.end())});

    uint16_t dd, dt;
    dos_datetime(y, mo, d, h, mi, s, dd, dt);
    std::vector<uint8_t> zip = build_diag_zip(files, dd, dt);
    std::string name = diag_zip_name(platform::app_version(), y, mo, d, h, mi, s);

    platform::log("diag upload: " + name + " (" + std::to_string(zip.size()) + " bytes, " + summary + ")");
    std::string out;
    bool ok = github_put_file(cfg, name, zip, std::string("Diagnostics from console (") + platform::app_version() + ")",
                              [](const HttpRequest& r) { return platform::http_request(r); }, out);
    platform::log(std::string("diag upload ") + (ok ? "ok: " : "FAILED: ") + out);
    result = ok ? "Uploaded " + out + " (" + summary + ")" : out;
    return ok;
}

}  // namespace ffsm
