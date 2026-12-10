// SPDX-License-Identifier: MIT
#include "diag_upload.hpp"

#include "config_file.hpp"
#include "ffsm/config.h"
#include "ffsm/diag.h"
#include "ffsm/github.h"
#include "ffsm/platform.h"
#include "ffsm/project.h"
#include "ffsm/relay.h"
#include "ffsm/zip.h"

namespace ffsm {
namespace {
// Always yields a usable config: a missing or malformed config.json means the defaults (relay target, nothing opted in).
Config load_cfg() {
    LoadedConfig lc = load_config_file();
    if (lc.state == ConfigState::Malformed) platform::log("config.json ignored for diagnostics: " + lc.note);
    return lc.state == ConfigState::Loaded ? lc.cfg : Config();
}
HttpFn real_http() { return [](const HttpRequest& r) { return platform::http_request(r); }; }

std::string relay_host(const std::string& url) {
    size_t b = url.find("://");
    b = b == std::string::npos ? 0 : b + 3;
    const size_t e = url.find('/', b);
    return url.substr(b, e == std::string::npos ? std::string::npos : e - b);
}

std::string sd_path_label(const std::string& zip_name) { return std::string(platform::output_dir_label()) + diag_sd_rel_path(zip_name); }

std::string attach_hint() {
    const std::string url = project::kIssuesUrl;
    return url.empty() ? "Attach this zip when opening an issue." : "Attach this zip when opening an issue at " + url + ".";
}
}  // namespace

bool run_credentials_check(std::string& result) {
    Config cfg = load_cfg();
    if (!cfg.use_github()) {
        result = "No credentials needed: diagnostics go to " + diag_target_line() + ".";
        return true;
    }
    if (!cfg.upload_ready()) { result = "config.json is missing: " + cfg.upload_missing(); return false; }
    bool ok = github_check_repo(cfg, real_http(), result);
    platform::log(std::string("credentials check ") + (ok ? "ok: " : "FAILED: ") + result);
    return ok;
}

std::string diag_target_line() {
    const Config cfg = load_cfg();
    if (cfg.use_github()) return "GitHub repo " + cfg.github_repo + " (developer config, " + cfg.inbox_dir + "/)";
    return "the maintainer's diagnostics relay service (" + relay_host(cfg.relay_url()) + ")";
}

// Only reports from the last 24 hours are sent (the Atmosphere folders also hold reports of other homebrew and old days).
static int64_t report_cutoff() {
    int y, mo, d, h, mi, s;
    if (!platform::now_utc_parts(y, mo, d, h, mi, s)) return 0;
    return utc_epoch(y, mo, d, h, mi, s) - 24 * 3600;
}

std::string diag_upload_status() {
    const Config cfg = load_cfg();
    if (cfg.use_github() && !cfg.upload_ready()) return "config.json is missing: " + cfg.upload_missing();
    std::string summary;
    collect_diagnostics(platform::sd_access(), summary, 60, 8u << 20, report_cutoff());
    return "Found: " + summary + " (reports of the last 24 hours)";
}

std::string collect_game_status(const platform::User* user, const SaveHint& loaded) {
    std::vector<TitleStatus> out;
    for (const auto& t : project::titles()) {
        TitleStatus ts;
        ts.name = t.short_name;
        ts.id = t.id;
        TitleInstall ti;
        ts.install_known = platform::query_title_install(t.id, ti);  // any failure: "unknown", never fatal
        if (ts.install_known) ts.install = ti;
        if (!user && loaded.known && !project::multi_title()) {
            ts.save_state = loaded.files ? 1 : 0;
            ts.save_files = loaded.files;
            ts.save_bytes = loaded.bytes;
        } else if (user) {
            std::string err;
            std::vector<platform::File> files;
            if (platform::open_save_for_title(*user, t.id, err)) {
                if (platform::read_all_files(files)) {
                    ts.save_state = 1;
                    ts.save_files = files.size();
                    for (const auto& f : files) ts.save_bytes += f.data.size();
                }
                platform::close_save();
            } else if (err.find("no save data") != std::string::npos) {
                ts.save_state = 0;
            }
        }
        out.push_back(std::move(ts));
    }
    return format_title_status(out);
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

namespace {
struct Bundle {
    std::vector<uint8_t> zip;
    std::string name, summary;
};

// Builds the zip. drop_optional: leave out the screenshots and saves (relay size limit); info.txt then says so.
Bundle build_bundle(const Config& cfg, const DiagOptions& opt, bool drop_optional) {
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
    std::string dropped_note;
    if (drop_optional) {
        const size_t n = drop_optional_files(files);
        if (n) {
            dropped_note = "left out (zip over the 25 MB upload limit): " + std::to_string(n) + " screenshot/save files\n";
            summary += "; " + std::to_string(n) + " screenshot/save files left out (too large)";
        }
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
    const std::string status = opt.game_status.empty() ? collect_game_status(nullptr) : opt.game_status;
    // Atmosphere crash report names/times and the app log are UTC; the console clock below is local time.
    std::string info = std::string("app version: ") + platform::app_version() + "\n" + platform::system_info() +
                       "created (utc): " + utc + "\ncreated (console local clock): " + local + "\ncontents: " + summary + "\n" +
                       dropped_note + diag_saves_info(opt.title_saves);
    if (!cfg.diag_contact_email.empty()) info += "contact email (optional, for follow-up only): " + cfg.diag_contact_email + "\n";
    info += "\n" + status;
    files.insert(files.begin(), {"info.txt", std::vector<uint8_t>(info.begin(), info.end())});

    uint16_t dd, dt;
    dos_datetime(y, mo, d, h, mi, s, dd, dt);
    Bundle b;
    b.zip = build_diag_zip(files, dd, dt);
    b.name = diag_zip_name(platform::app_version(), y, mo, d, h, mi, s);
    b.summary = summary;
    return b;
}

bool write_zip_to_sd(const Bundle& b, std::string& err) {
    return platform::write_output_file(diag_sd_rel_path(b.name), b.zip, err);
}
}  // namespace

bool save_diag_to_sd(std::string& result, const DiagOptions& opt) {
    const Config cfg = load_cfg();
    const Bundle b = build_bundle(cfg, opt, false);
    std::string err;
    if (!write_zip_to_sd(b, err)) {
        platform::log("diag save to SD FAILED: " + err);
        result = "Could not save the diagnostics to the SD card: " + err;
        return false;
    }
    platform::log("diag saved to SD: " + sd_path_label(b.name) + " (" + std::to_string(b.zip.size()) + " bytes)");
    result = "Saved to SD: " + sd_path_label(b.name) + ". " + attach_hint();
    return true;
}

bool run_diag_upload(std::string& result, const DiagOptions& opt, bool* saved_to_sd) {
    if (saved_to_sd) *saved_to_sd = false;
    const Config cfg = load_cfg();

    if (cfg.use_github()) {  // developer flow: commit to the inbox branch, unchanged
        if (!cfg.upload_ready()) { result = "config.json is missing: " + cfg.upload_missing(); platform::log("diag upload: " + result); return false; }
        const Bundle b = build_bundle(cfg, opt, false);
        platform::log("diag upload: " + b.name + " (" + std::to_string(b.zip.size()) + " bytes, " + b.summary + ")");
        std::string out;
        bool ok = github_put_file(cfg, b.name, b.zip, std::string("Diagnostics from console (") + platform::app_version() + ")", real_http(), out);
        platform::log(std::string("diag upload ") + (ok ? "ok: " : "FAILED: ") + out);
        result = ok ? "Uploaded " + out + " (" + b.summary + ")" : out;
        return ok;
    }

    // Public flow: relay, with the SD card as the fallback.
    Bundle b = build_bundle(cfg, opt, false);
    if (!relay_fits(b.zip.size()) && (!opt.saves.empty() || opt.album)) b = build_bundle(cfg, opt, true);
    platform::log("diag relay: " + b.name + " (" + std::to_string(b.zip.size()) + " bytes, " + b.summary + ")");
    RelayReply rr;
    if (relay_fits(b.zip.size())) {
        rr = relay_send(real_http(), cfg.relay_url(), cfg.relay_signature(), project::kAppId, platform::app_version(), cfg.diag_contact_email, b.zip);
    } else {
        rr.status = 413;
        rr.message = "the zip is " + std::to_string(b.zip.size() / (1024 * 1024)) + " MB, over the 25 MB upload limit";
    }
    if (rr.ok) {
        platform::log("diag relay ok: " + rr.file);
        result = rr.message + " (" + b.summary + ")";
        return true;
    }
    platform::log("diag relay FAILED: " + rr.message);
    std::string err;
    if (write_zip_to_sd(b, err)) {
        if (saved_to_sd) *saved_to_sd = true;
        platform::log("diag saved to SD instead: " + sd_path_label(b.name));
        result = "Not sent: " + rr.message + ". Saved to SD instead: " + sd_path_label(b.name) + ". " + attach_hint();
    } else {
        result = "Not sent: " + rr.message + ". Saving to the SD card failed too: " + err;
    }
    return false;
}

}  // namespace ffsm
