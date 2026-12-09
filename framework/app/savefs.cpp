// SPDX-License-Identifier: MIT
#include "savefs.h"

#include <dirent.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstring>
#include <ctime>

namespace nx {
namespace {

void mkdirs(const std::string& path) {
    for (size_t i = 1; i < path.size(); ++i)
        if (path[i] == '/') mkdir(path.substr(0, i).c_str(), 0777);
    mkdir(path.c_str(), 0777);
}

}  // namespace

bool list_users(std::vector<User>& out) {
    AccountUid uids[ACC_USER_LIST_SIZE];
    s32 total = 0;
    if (R_FAILED(accountListAllUsers(uids, ACC_USER_LIST_SIZE, &total))) return false;
    for (s32 i = 0; i < total; ++i) {
        User u{uids[i], "?"};
        AccountProfile prof;
        if (R_SUCCEEDED(accountGetProfile(&prof, uids[i]))) {
            AccountProfileBase base;
            AccountUserData ud;
            if (R_SUCCEEDED(accountProfileGet(&prof, &ud, &base)))
                u.nickname.assign(base.nickname, strnlen(base.nickname, sizeof(base.nickname)));
            accountProfileClose(&prof);
        }
        out.push_back(u);
    }
    return true;
}

Result mount_save(const User& u) { return mount_save(u, ffsm::project::active_title_id_value()); }

Result mount_save(const User& u, uint64_t title_id) {
    FsSaveDataAttribute attr = {};
    attr.application_id = title_id;
    attr.save_data_type = FsSaveDataType_Account;
    std::memcpy(&attr.uid, &u.uid, sizeof(attr.uid));
    FsFileSystem fs;
    Result rc = fsOpenSaveDataFileSystem(&fs, FsSaveDataSpaceId_User, &attr);
    if (R_FAILED(rc)) return rc;
    if (fsdevMountDevice("save", fs) < 0) {
        fsFsClose(&fs);
        return MAKERESULT(Module_Libnx, LibnxError_IoError);
    }
    return 0;
}

void unmount_save() { fsdevUnmountDevice("save"); }

bool list_files(std::vector<std::string>& names) {
    DIR* d = opendir("save:/");
    if (!d) return false;
    while (dirent* e = readdir(d))
        if (e->d_type == DT_REG) names.push_back(e->d_name);
    closedir(d);
    return true;
}

bool read_file(const std::string& name, std::vector<uint8_t>& data) {
    FILE* f = fopen(name.c_str(), "rb");
    if (!f) return false;
    uint8_t buf[0x4000];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) data.insert(data.end(), buf, buf + n);
    fclose(f);
    return true;
}

bool read_all_files(std::vector<NamedFile>& out) {
    std::vector<std::string> names;
    if (!list_files(names)) return false;
    for (const auto& n : names) {
        NamedFile f;
        f.name = n;
        if (!read_file("save:/" + n, f.data)) return false;
        out.push_back(std::move(f));
    }
    return true;
}

bool write_sd_file(const std::string& path, const std::vector<uint8_t>& data, std::string& err) {
    size_t slash = path.find_last_of('/');
    if (slash != std::string::npos) mkdirs(path.substr(0, slash));
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { err = "cannot create " + path; return false; }
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = (fclose(f) == 0) && ok;
    if (!ok) { err = "write failed: " + path; return false; }
    std::vector<uint8_t> back;
    if (!read_file(path, back) || back != data) { err = "verify failed: " + path; return false; }
    return true;
}

void now_parts(int& y, int& mo, int& d, int& h, int& mi, int& s) {
    time_t now = time(nullptr);
    tm* t = localtime(&now);
    y = t->tm_year + 1900; mo = t->tm_mon + 1; d = t->tm_mday; h = t->tm_hour; mi = t->tm_min; s = t->tm_sec;
}

bool write_save_file(const std::string& name, const std::vector<uint8_t>& data, std::string& err) {
    std::string path = "save:/" + name;
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { err = "cannot open " + name + " for writing"; return false; }
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = (fclose(f) == 0) && ok;
    if (!ok) { err = "write failed for " + name + " (save data full?)"; return false; }
    std::vector<uint8_t> back;
    if (!read_file(path, back) || back != data) { err = "read-back mismatch for " + name; return false; }
    return true;
}

bool delete_save_file(const std::string& name, std::string& err) {
    if (remove(("save:/" + name).c_str()) != 0) { err = "cannot delete " + name; return false; }
    return true;
}

bool commit_save(std::string& err) {
    if (fsdevCommitDevice("save") != 0) { err = "fsdevCommitDevice failed"; return false; }
    return true;
}

bool save_free_space(int64_t& bytes) {
    FsFileSystem* fs = fsdevGetDeviceFileSystem("save");
    if (!fs) return false;
    s64 freeb = 0;
    if (R_FAILED(fsFsGetFreeSpace(fs, "/", &freeb))) return false;
    bytes = freeb;
    return true;
}


}  // namespace nx
