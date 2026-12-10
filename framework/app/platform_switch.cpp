// SPDX-License-Identifier: MIT
// Switch implementation of ffsm/platform.h on top of nx/savefs.
#include "ffsm/platform.h"
#include "ffsm/project.h"
#include "ffsm/game.h"

#include <dirent.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstring>

#include "savefs.h"

#ifndef APP_VERSION
#define APP_VERSION "0.0.0"
#endif

namespace ffsm::platform {
namespace {
std::vector<nx::User> g_users;  // parallel to the ids handed to the UI

std::string uid_str(const AccountUid& u) {
    char b[40];
    std::snprintf(b, sizeof(b), "%016llx%016llx", (unsigned long long)u.uid[0], (unsigned long long)u.uid[1]);
    return b;
}
const nx::User* find(const User& u) {
    for (const auto& n : g_users)
        if (uid_str(n.uid) == u.id) return &n;
    return nullptr;
}
}  // namespace

bool list_users(std::vector<User>& out) {
    // Open the account service only for the call and close it again: homebrew runs inside the long-lived
    // hbloader process, so a session that is never closed would stay open for the next NRO.
    if (R_FAILED(accountInitialize(AccountServiceType_Application))) return false;
    g_users.clear();
    bool ok = nx::list_users(g_users);
    accountExit();
    if (!ok) return false;
    for (const auto& n : g_users) out.push_back({n.nickname, uid_str(n.uid)});
    return true;
}

bool open_save(const User& u, std::string& err) { return open_save_for_title(u, project::active_title_id(), err); }

bool open_save_for_title(const User& u, const std::string& title_id, std::string& err) {
    const nx::User* n = find(u);
    if (!n) { err = "unknown user"; return false; }
    Result rc = nx::mount_save(*n, project::title_id_to_number(title_id));
    if (R_FAILED(rc)) {
        if (rc == 0x7D402) {  // fs: save data not found
            err = "This user has no save data for the game yet. Start the game once with this user, or pick another user.";
            return false;
        }
        char b[96];
        std::snprintf(b, sizeof(b), "Mount failed (0x%x). Close the game and check this user has a save.", rc);
        err = b;
        return false;
    }
    return true;
}

void close_save() { nx::unmount_save(); }

bool read_all_files(std::vector<File>& out) {
    std::vector<nx::NamedFile> files;
    if (!nx::read_all_files(files)) return false;
    for (auto& f : files) out.push_back({f.name, std::move(f.data)});
    return true;
}

bool write_save_file(const std::string& name, const std::vector<uint8_t>& data, std::string& err) {
    if (!game::is_save_file_name(name)) { err = "refusing to write " + name + ": not a save file"; return false; }
    return nx::write_save_file(name, data, err);
}
bool delete_save_file(const std::string& name, std::string& err) {
    if (!game::is_slot_name(name)) { err = "refusing to delete " + name + ": not a save slot"; return false; }
    return nx::delete_save_file(name, err);
}
bool commit_save(std::string& err) { return nx::commit_save(err); }
bool save_free_space(int64_t& bytes) { return nx::save_free_space(bytes); }

bool write_output_file(const std::string& rel, const std::vector<uint8_t>& data, std::string& err) {
    return nx::write_sd_file(project::sd_app_dir() + rel, data, err);
}

void now_parts(int& y, int& mo, int& d, int& h, int& mi, int& s) { nx::now_parts(y, mo, d, h, mi, s); }
bool now_utc_parts(int& y, int& mo, int& d, int& h, int& mi, int& s) {
    // The user system clock is UTC regardless of the time zone setting. Open the time service only for this call
    // (a service left open would survive into the next NRO, see framework/docs/LESSONS.md).
    if (R_FAILED(timeInitialize())) return false;
    u64 t = 0;
    Result rc = timeGetCurrentTime(TimeType_UserSystemClock, &t);
    timeExit();
    if (R_FAILED(rc)) return false;
    time_t tt = static_cast<time_t>(t);
    tm g;
    gmtime_r(&tt, &g);
    y = g.tm_year + 1900; mo = g.tm_mon + 1; d = g.tm_mday; h = g.tm_hour; mi = g.tm_min; s = g.tm_sec;
    return true;
}

// Asks ns (the application manager) for the content meta of the title: base game (type Application), update (Patch) and add-on content.
// ns is opened for this call only and closed again (a service left open survives into the next NRO, see LESSONS.md). Untested on device.
bool query_title_install(const std::string& title_id, TitleInstall& out) {
    out = TitleInstall();
    if (R_FAILED(nsInitialize())) return false;
    NsApplicationContentMetaStatus list[64];
    s32 count = 0;
    const Result rc = nsListApplicationContentMetaStatus(project::title_id_to_number(title_id), 0, list, 64, &count);
    nsExit();
    if (R_FAILED(rc)) return false;
    for (s32 i = 0; i < count && i < 64; ++i) {
        const NsApplicationContentMetaStatus& m = list[i];
        if (m.meta_type == NcmContentMetaType_Application) {
            out.base = true;
            out.base_version = m.version;
            switch (m.storageID) {
                case NcmStorageId_GameCard: out.storage = "Game card"; break;
                case NcmStorageId_SdCard: out.storage = "SD Card"; break;
                case NcmStorageId_BuiltInUser: out.storage = "NAND/eMMC"; break;
                case NcmStorageId_BuiltInSystem: out.storage = "System NAND"; break;
                default: out.storage = "storage " + std::to_string(m.storageID); break;
            }
        } else if (m.meta_type == NcmContentMetaType_Patch) {
            if (!out.update || m.version > out.update_version) out.update_version = m.version;
            out.update = true;
        } else if (m.meta_type == NcmContentMetaType_AddOnContent) {
            ++out.dlc;
        }
    }
    return true;
}

const char* game_id() { return project::active_title_id().c_str(); }
const char* output_dir_label() { static const std::string s = project::sd_app_dir(); return s.c_str(); }
const char* app_version() { return APP_VERSION; }
bool is_dev_build() { return is_dev_version(APP_VERSION); }

namespace {
// The album is not at sdmc:/Nintendo/Album on an emuMMC setup (Nintendo/ is redirected) and may live in system
// memory, so paths below "Nintendo/Album" are read through the console's own image-directory file systems
// (SD first, then NAND), mounted on first use and unmounted at exit.
struct AlbumMounts {
    bool tried = false, sd = false, nand = false;
    void ensure() {
        if (tried) return;
        tried = true;
        FsFileSystem fs;
        if (R_SUCCEEDED(fsOpenImageDirectoryFileSystem(&fs, FsImageDirectoryId_Sd))) {
            if (fsdevMountDevice("ffsmalbsd", fs) >= 0) sd = true; else fsFsClose(&fs);
        }
        if (R_SUCCEEDED(fsOpenImageDirectoryFileSystem(&fs, FsImageDirectoryId_Nand))) {
            if (fsdevMountDevice("ffsmalbnd", fs) >= 0) nand = true; else fsFsClose(&fs);
        }
    }
    ~AlbumMounts() {
        if (sd) fsdevUnmountDevice("ffsmalbsd");
        if (nand) fsdevUnmountDevice("ffsmalbnd");
    }
} g_album;

std::vector<std::string> candidates(const std::string& rel) {
    static const std::string album = "Nintendo/Album";
    std::vector<std::string> c;
    if (rel.compare(0, album.size(), album) == 0) {
        g_album.ensure();
        std::string sub = rel.substr(album.size());
        if (!sub.empty() && sub[0] == '/') sub.erase(0, 1);
        if (g_album.sd) c.push_back("ffsmalbsd:/" + sub);
        if (g_album.nand) c.push_back("ffsmalbnd:/" + sub);
        // direct emuMMC paths, e.g. sdmc:/emuMMC/SD00/Nintendo/Album (found by listing sdmc:/emuMMC)
        if (DIR* d = opendir("sdmc:/emuMMC")) {
            while (dirent* e = readdir(d))
                if (e->d_type == DT_DIR && e->d_name[0] != '.') c.push_back(std::string("sdmc:/emuMMC/") + e->d_name + "/Nintendo/Album" + (sub.empty() ? "" : "/" + sub));
            closedir(d);
        }
    }
    c.push_back("sdmc:/" + rel);
    return c;
}

bool mkdirs_sd(const std::string& rel) {  // mkdir -p under sdmc:/
    std::string cur = "sdmc:";
    size_t pos = 0;
    while (pos < rel.size()) {
        size_t next = rel.find('/', pos);
        if (next == std::string::npos) next = rel.size();
        if (next > pos) {
            cur += "/" + rel.substr(pos, next - pos);
            mkdir(cur.c_str(), 0777);  // an existing folder is fine
        }
        pos = next + 1;
    }
    struct stat st;
    return stat(("sdmc:/" + rel).c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool list_kind(const std::string& rel, std::vector<std::string>& names, unsigned char kind) {
    bool opened = false;
    for (const auto& path : candidates(rel)) {
        DIR* d = opendir(path.c_str());
        if (!d) continue;
        opened = true;
        size_t before = names.size();
        while (dirent* e = readdir(d))
            if (e->d_type == kind && e->d_name[0] != '.') names.push_back(e->d_name);
        closedir(d);
        if (names.size() > before) return true;  // the first place that has something wins
    }
    return opened;
}
}  // namespace

SdAccess sd_access() {
    SdAccess a;
    a.list = [](const std::string& dir, std::vector<std::string>& names) { return list_kind(dir, names, DT_REG); };
    a.list_dirs = [](const std::string& dir, std::vector<std::string>& names) { return list_kind(dir, names, DT_DIR); };
    a.read = [](const std::string& path, std::vector<uint8_t>& data) {
        for (const auto& p : candidates(path)) {
            FILE* f = fopen(p.c_str(), "rb");
            if (!f) continue;
            uint8_t buf[0x4000];
            size_t n;
            while ((n = fread(buf, 1, sizeof(buf), f)) > 0) data.insert(data.end(), buf, buf + n);
            fclose(f);
            return true;
        }
        return false;
    };
    a.remove = [](const std::string& path) { return remove(candidates(path).back().c_str()) == 0; };  // last candidate = plain sdmc:/ path
    a.mkdirs = [](const std::string& path) { return mkdirs_sd(path); };
    a.write = [](const std::string& path, const std::vector<uint8_t>& data, std::string& err) {
        const size_t slash = path.rfind('/');
        if (slash != std::string::npos) mkdirs_sd(path.substr(0, slash));
        const std::string full = "sdmc:/" + path;
        FILE* f = fopen(full.c_str(), "wb");
        if (!f) { err = "cannot create " + path; return false; }
        const bool wrote = data.empty() || fwrite(data.data(), 1, data.size(), f) == data.size();
        const bool closed = fclose(f) == 0;
        if (!wrote || !closed) { err = "write failed (SD card full?): " + path; remove(full.c_str()); return false; }
        std::vector<uint8_t> back;
        FILE* r = fopen(full.c_str(), "rb");
        if (r) {
            uint8_t buf[0x4000];
            size_t n;
            while ((n = fread(buf, 1, sizeof(buf), r)) > 0) back.insert(back.end(), buf, buf + n);
            fclose(r);
        }
        if (back != data) { err = "verify failed: " + path; remove(full.c_str()); return false; }
        return true;
    };
    a.rename = [](const std::string& from, const std::string& to) {
        struct stat st;
        if (stat(("sdmc:/" + to).c_str(), &st) == 0) return false;  // FAT: never replaces
        return rename(("sdmc:/" + from).c_str(), ("sdmc:/" + to).c_str()) == 0;
    };
    return a;
}

bool read_sd_text(const std::string& rel, std::string& out) {
    std::vector<uint8_t> d;
    if (!sd_access().read(rel, d)) return false;
    out.assign(d.begin(), d.end());
    return true;
}

bool is_title_override() {
    AppletType t = appletGetAppletType();
    return t == AppletType_Application || t == AppletType_SystemApplication;
}

std::string system_info() {
    std::string s;
    if (serviceIsActive(setsysGetServiceSession())) {
        SetSysFirmwareVersion fw;
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fw))) s += std::string("firmware: ") + fw.display_version + "\n";
    }
    s += std::string("applet type: ") + std::to_string((int)appletGetAppletType()) + "\n";
    return s;
}

bool set_next_launch(const std::string& rel) {
    const std::string path = "sdmc:/" + rel;
    struct stat st;
    if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
    if (!envHasNextLoad()) return false;  // not started by the homebrew loader (e.g. as a title): nothing can chain-load
    const Result rc = envSetNextLoad(path.c_str(), ("\"" + path + "\"").c_str());
    return R_SUCCEEDED(rc);
}

void log(const std::string& line) {
    static bool first = true;
    static const std::string dir_s = project::sd_app_dir() + "logs";
    static const std::string path_s = dir_s + "/" + project::prefixed(".log");
    static const std::string old_s = path_s + ".old";
    const char* dir = dir_s.c_str();
    const char* path = path_s.c_str();
    if (first) {
        first = false;
        mkdir("sdmc:/switch", 0777); mkdir(("sdmc:/" + project::root_dir()).c_str(), 0777); mkdir(project::sd_app_dir().c_str(), 0777); mkdir(dir, 0777);
        struct stat st;
        if (stat(path, &st) == 0 && st.st_size > 200 * 1024) {
            remove(old_s.c_str());
            rename(path, old_s.c_str());
        }
    }
    FILE* f = fopen(path, "ab");
    if (!f) return;
    int y, mo, d, h, mi, sec;
    bool utc = now_utc_parts(y, mo, d, h, mi, sec);
    if (!utc) now_parts(y, mo, d, h, mi, sec);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d%s %s\n", y, mo, d, h, mi, sec, utc ? "Z" : "(local)", line.c_str());
    fclose(f);
}

}  // namespace ffsm::platform
