// SPDX-License-Identifier: MIT
// libnx glue: account list, save mount, file read/write/delete, commit, free space.
#pragma once
#include <switch.h>
#include "ffsm/project.h"

#include <cstdint>
#include <string>
#include <vector>

namespace nx {

// The save mounted is the active title's (ffsm::project::active_title_id_value(): TITLE_ID, or the pick among TITLES).

struct User {
    AccountUid uid;
    std::string nickname;
};

bool list_users(std::vector<User>& out);

// Mounts the user's save as device "save:". Returns a libnx Result (0 = ok).
Result mount_save(const User& u);                           // the active title
Result mount_save(const User& u, uint64_t title_id);        // a given title
void unmount_save();

bool list_files(std::vector<std::string>& names);  // regular files in save:/
bool read_file(const std::string& name, std::vector<uint8_t>& data);

struct NamedFile {
    std::string name;
    std::vector<uint8_t> data;
};
bool read_all_files(std::vector<NamedFile>& out);  // every regular file of save:/

bool write_sd_file(const std::string& path, const std::vector<uint8_t>& data, std::string& err);  // creates dirs
void now_parts(int& y, int& mo, int& d, int& h, int& mi, int& s);

// Direct changes to the mounted save ("save:"). Journaled until commit_save(); unmount without commit discards them.
bool write_save_file(const std::string& name, const std::vector<uint8_t>& data, std::string& err);  // reads back and compares
bool delete_save_file(const std::string& name, std::string& err);
bool commit_save(std::string& err);
bool save_free_space(int64_t& bytes);


}  // namespace nx
