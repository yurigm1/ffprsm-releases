// SPDX-License-Identifier: MIT
// PC implementation of ffsm/platform.h: saves come from a folder (env FFSM_SAVES_DIR, default ./test_saves),
// output goes to ./pc_sdmc/switch/ffsm/<app id>/. Lets the UI be tested on Linux/WSLg.
#include <ctime>
#include "ffsm/project.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

#include <algorithm>
#include <map>

#include "ffsm/platform.h"
#include "ffsm/game.h"

#ifndef APP_VERSION
#define APP_VERSION "0.0.0-pc"
#endif

namespace fs = std::filesystem;

namespace ffsm::platform {
namespace {
// Staged direct changes (like the Switch journal): visible to read_all_files, permanent only after commit_save().
std::map<std::string, std::vector<uint8_t>> g_stage;
std::vector<std::string> g_removed;
// Test hook: FFSM_PC_FAIL=write|verify|commit|backup injects that failure; FFSM_PC_FREE=<bytes> sets the free space.
bool inject(const char* what) { const char* e = std::getenv("FFSM_PC_FAIL"); return e && std::string(e) == what; }

// The test saves of a title: <FFSM_SAVES_DIR>/<TITLE_ID>/ when it exists; for a single-title project (or the first title,
// TITLE_ID) the folder itself. A further title without its own folder has no save (like a title never started).
fs::path saves_dir_for(const std::string& title_id) {
    const char* e = std::getenv("FFSM_SAVES_DIR");
    const fs::path base = e ? e : "test_saves";
    const fs::path own = base / title_id;
    std::error_code ec;
    if (fs::is_directory(own, ec)) return own;
    if (project::multi_title() && project::title_index_for_id(title_id) != 0) return base / "__no_save_for_this_title__";
    return base;
}
// The title whose save is open (set by open_save*, cleared by close_save): read/write/commit follow it, not the active title.
std::string g_open_id;
fs::path saves_dir() { return saves_dir_for(g_open_id.empty() ? project::active_title_id() : g_open_id); }
fs::path out_root() { return fs::path("pc_sdmc") / project::app_dir(); }

bool slurp(const fs::path& p, std::vector<uint8_t>& d) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    d.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}
}  // namespace

bool list_users(std::vector<User>& out) {
    out.push_back({"PC test user", "pc"});
    // Test hook: FFSM_PC_USERS=2 adds a second user who has no save data (like a profile that never ran the game).
    const char* n = std::getenv("FFSM_PC_USERS");
    if (n && std::atoi(n) >= 2) out.push_back({"User without save", "nosave"});
    return true;
}

bool open_save(const User& u, std::string& err) { return open_save_for_title(u, project::active_title_id(), err); }

bool open_save_for_title(const User& u, const std::string& title_id, std::string& err) {
    const int ti = project::title_index_for_id(title_id);
    const std::string name = ti >= 0 ? project::titles()[static_cast<size_t>(ti)].name : title_id;
    if (u.id == "nosave") { err = "Mount failed (0x2e402): this user has no save data for the game."; return false; }
    if (!fs::is_directory(saves_dir_for(title_id))) {
        err = project::multi_title() ? "Mount failed (0x7d402): no save data for " + name + " (PC preview: no folder <test saves>/" + title_id + ")."
                                     : "Test saves folder not found: " + saves_dir_for(title_id).string();
        return false;
    }
    g_open_id = title_id;
    return true;
}

void close_save() { g_stage.clear(); g_removed.clear(); g_open_id.clear(); }  // no commit = discard

bool read_all_files(std::vector<File>& out) {
    std::error_code ec;
    std::map<std::string, std::vector<uint8_t>> m;
    for (const auto& e : fs::directory_iterator(saves_dir(), ec)) {
        if (!e.is_regular_file()) continue;
        std::string name = e.path().filename().string();
        if (name == ".nx_save_meta.bin") continue;  // JKSV metadata, not part of the save
        std::vector<uint8_t> d;
        if (!slurp(e.path(), d)) return false;
        m[name] = std::move(d);
    }
    if (ec) return false;
    for (auto& st : g_stage) m[st.first] = st.second;
    for (auto& r : g_removed) m.erase(r);
    for (auto& kv : m) out.push_back({kv.first, std::move(kv.second)});
    return true;
}

bool write_save_file(const std::string& name, const std::vector<uint8_t>& data, std::string& err) {
    if (!game::is_save_file_name(name)) { err = "refusing to write " + name + ": not a save file"; return false; }
    if (inject("write")) { err = "injected write failure"; return false; }
    g_stage[name] = data;
    if (inject("verify")) g_stage[name][0] ^= 0xFF;  // simulate data that does not read back correctly
    g_removed.erase(std::remove(g_removed.begin(), g_removed.end(), name), g_removed.end());
    return true;
}

bool delete_save_file(const std::string& name, std::string& err) {
    if (!game::is_slot_name(name)) { err = "refusing to delete " + name + ": not a save slot"; return false; }
    g_stage.erase(name);
    g_removed.push_back(name);
    return true;
}

bool commit_save(std::string& err) {
    if (inject("commit")) { err = "injected commit failure"; return false; }
    std::error_code ec;
    for (auto& st : g_stage) {
        fs::path p = saves_dir() / st.first, tmp = saves_dir() / (st.first + ".tmp");
        std::ofstream f(tmp, std::ios::binary);
        f.write(reinterpret_cast<const char*>(st.second.data()), static_cast<std::streamsize>(st.second.size()));
        f.close();
        fs::rename(tmp, p, ec);
        if (ec) { err = "rename failed: " + ec.message(); return false; }
    }
    for (auto& r : g_removed) fs::remove(saves_dir() / r, ec);
    g_stage.clear();
    g_removed.clear();
    return true;
}

bool save_free_space(int64_t& bytes) {
    const char* e = std::getenv("FFSM_PC_FREE");
    bytes = (e && *e) ? std::atoll(e) : (64 << 20);
    return true;
}

bool write_output_file(const std::string& rel, const std::vector<uint8_t>& data, std::string& err) {
    if (inject("backup") && rel.compare(0, 8, "backups/") == 0) { err = "injected backup failure"; return false; }
    fs::path p = out_root() / rel;
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary);
    if (!f) { err = "cannot create " + p.string(); return false; }
    f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    f.close();
    std::vector<uint8_t> back;
    if (!slurp(p, back) || back != data) { err = "verify failed: " + p.string(); return false; }
    return true;
}

void now_parts(int& y, int& mo, int& d, int& h, int& mi, int& s) {
    time_t now = time(nullptr);
    tm* t = localtime(&now);
    y = t->tm_year + 1900; mo = t->tm_mon + 1; d = t->tm_mday; h = t->tm_hour; mi = t->tm_min; s = t->tm_sec;
}
bool now_utc_parts(int& y, int& mo, int& d, int& h, int& mi, int& s) {
    time_t now = time(nullptr);
    tm g;
    gmtime_r(&now, &g);
    y = g.tm_year + 1900; mo = g.tm_mon + 1; d = g.tm_mday; h = g.tm_hour; mi = g.tm_min; s = g.tm_sec;
    return true;
}

bool query_title_install(const std::string& title_id, TitleInstall& out) {
    std::error_code ec;
    out = TitleInstall();
    out.base = fs::is_directory(saves_dir_for(title_id), ec);
    if (!out.base) return true;
    out.storage = "SD Card (PC mock)";
    const char* e = std::getenv("FFSM_PC_UPDATES");
    if (e && (std::string(",") + e + ",").find("," + title_id + ",") != std::string::npos) {
        out.update = true;
        out.update_version = 65536;
    }
    return true;
}

const char* game_id() { return project::active_title_id().c_str(); }
const char* output_dir_label() { static const std::string s = "pc_sdmc/" + project::app_dir() + "/"; return s.c_str(); }
const char* app_version() { return APP_VERSION; }
bool is_dev_build() { return is_dev_version(APP_VERSION); }

SdAccess sd_access() {
    SdAccess a;
    a.list = [](const std::string& dir, std::vector<std::string>& names) {
        std::error_code ec;
        fs::path p = fs::path("pc_sdmc") / dir;
        if (!fs::is_directory(p, ec)) return false;
        for (const auto& e : fs::directory_iterator(p, ec))
            if (e.is_regular_file()) names.push_back(e.path().filename().string());
        return true;
    };
    a.list_dirs = [](const std::string& dir, std::vector<std::string>& names) {
        std::error_code ec;
        fs::path p = fs::path("pc_sdmc") / dir;
        if (!fs::is_directory(p, ec)) return false;
        for (const auto& e : fs::directory_iterator(p, ec))
            if (e.is_directory()) names.push_back(e.path().filename().string());
        return true;
    };
    a.read = [](const std::string& path, std::vector<uint8_t>& data) { return slurp(fs::path("pc_sdmc") / path, data); };
    a.remove = [](const std::string& path) { std::error_code ec; return fs::remove(fs::path("pc_sdmc") / path, ec); };
    a.mkdirs = [](const std::string& path) { std::error_code ec; fs::create_directories(fs::path("pc_sdmc") / path, ec); return !ec; };
    a.write = [](const std::string& path, const std::vector<uint8_t>& data, std::string& err) {
        const fs::path p = fs::path("pc_sdmc") / path;
        std::error_code ec;
        fs::create_directories(p.parent_path(), ec);
        {
            std::ofstream f(p, std::ios::binary);
            if (!f) { err = "cannot create " + path; return false; }
            f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
            if (!f) { err = "write failed: " + path; return false; }
        }
        std::vector<uint8_t> back;
        if (!slurp(p, back) || back != data) { err = "verify failed: " + path; return false; }
        return true;
    };
    a.rename = [](const std::string& from, const std::string& to) {
        std::error_code ec;
        if (fs::exists(fs::path("pc_sdmc") / to, ec)) return false;  // like FAT: never replaces
        fs::rename(fs::path("pc_sdmc") / from, fs::path("pc_sdmc") / to, ec);
        return !ec;
    };
    return a;
}

bool read_sd_text(const std::string& rel, std::string& out) {
    std::vector<uint8_t> d;
    if (!slurp(fs::path("pc_sdmc") / rel, d)) return false;
    out.assign(d.begin(), d.end());
    return true;
}

bool is_title_override() { return !(std::getenv("FFSM_PC_APPLET") && *std::getenv("FFSM_PC_APPLET")); }  // FFSM_PC_APPLET=1 pretends to be applet mode

std::string system_info() { return "firmware: PC test build\n"; }

bool set_next_launch(const std::string& rel) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::path("pc_sdmc") / rel, ec)) return false;
    log("launch requested (PC: nothing is started): " + rel);
    return true;
}

void log(const std::string& line) {
    static bool first = true;
    fs::path dir = out_root() / "logs";
    fs::path path = dir / project::prefixed(".log");
    std::error_code ec;
    if (first) {
        first = false;
        fs::create_directories(dir, ec);
        if (fs::exists(path, ec) && fs::file_size(path, ec) > 200 * 1024) fs::rename(path, dir / project::prefixed(".log.old"), ec);
    }
    std::ofstream f(path, std::ios::app);
    int y, mo, d, h, mi, s;
    now_utc_parts(y, mo, d, h, mi, s);
    char ts[40];
    std::snprintf(ts, sizeof(ts), "%04d-%02d-%02d %02d:%02d:%02dZ ", y, mo, d, h, mi, s);
    f << ts << line << "\n";
}

}  // namespace ffsm::platform
