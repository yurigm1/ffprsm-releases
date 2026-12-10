// SPDX-License-Identifier: MIT
// What the UI needs from the system. Two implementations: Switch (libnx, nx/platform_switch.cpp)
// and PC (ui/src/platform_pc.cpp, reads a test-saves folder). The UI never includes libnx.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "ffsm/diag.h"
#include "ffsm/http.h"

namespace ffsm::platform {

struct User {
    std::string nickname;
    std::string id;  // opaque, platform specific
};

struct File {
    std::string name;
    std::vector<uint8_t> data;
};

bool list_users(std::vector<User>& out);
bool open_save(const User& u, std::string& err);  // Switch: mount the save read-only. PC: select the test folder
// The same for one named title of a multi-title project, WITHOUT touching project::active_title (so a collection such as the
// Diagnostics upload never races with the UI's active title). Only one save is open at a time: call close_save() before the
// next open_save* and always after reading. open_save(u) is open_save_for_title(u, active title id).
bool open_save_for_title(const User& u, const std::string& title_id, std::string& err);
void close_save();
bool read_all_files(std::vector<File>& out);      // every regular file of the opened save

// --- direct changes to the opened save (only files game::is_slot_name() accepts; restore: game::is_save_file_name()) ---
// Switch: written into the save's journal; PC: staged. Nothing is permanent until commit_save(); close_save() without a
// commit discards everything.
bool write_save_file(const std::string& name, const std::vector<uint8_t>& data, std::string& err);  // read back and verified
bool delete_save_file(const std::string& name, std::string& err);
bool commit_save(std::string& err);
bool save_free_space(int64_t& bytes);  // false when unknown

// Writes under the app folder of the SD card (Switch: sdmc:/switch/ffsm/<app id>/, PC: ./pc_sdmc/switch/ffsm/<app id>/; app id from project.conf).
// rel is relative to it, e.g. "modded/x.zip". Re-reads the file to verify.
bool write_output_file(const std::string& rel, const std::vector<uint8_t>& data, std::string& err);

// --- diagnostics / upload support ---
// SD card access for reading reports (paths relative to the SD root; PC: ./pc_sdmc/).
SdAccess sd_access();
bool read_sd_text(const std::string& rel, std::string& out);
bool is_title_override();                  // true when running over a game (hold R): the saves are only usable then
std::string system_info();                 // firmware, applet type... one "key: value" per line
// Makes the homebrew loader start another NRO when this app exits (rel = path relative to the SD root, e.g. "switch/ffsm/ffxsm.nro").
// Returns false when that is not possible (not started from the homebrew menu / sphaira, or the file is missing); nothing is queued then.
// The caller then ends the app (App::launch does both). PC: logs the path and returns true (nothing is started).
bool set_next_launch(const std::string& rel);
void log(const std::string& line);         // appends to <app folder>/logs/<app id>.log (rotated at ~200 KB)
HttpResponse http_request(const HttpRequest& rq);  // HTTPS via libcurl (ui/src/http_curl.cpp)
void http_shutdown();  // curl_global_cleanup if http_request ever ran; call once at exit, after every network thread is done

void now_parts(int& y, int& mo, int& d, int& h, int& mi, int& s);        // console LOCAL clock (used for file names)
bool now_utc_parts(int& y, int& mo, int& d, int& h, int& mi, int& s);    // true UTC, independent of the console time zone; false if unavailable
// Installed-game status of one title for the Diagnostics info.txt. Switch: libnx ns (content meta status: base, update, DLC, storage);
// PC preview: a mock from folder presence (the test saves folder of the title = installed; FFSM_PC_UPDATES = comma list of title ids that
// have an update). Returns false when the console could not be asked: the caller prints "unknown", it is never an error.
bool query_title_install(const std::string& title_id, TitleInstall& out);

const char* app_version();
bool is_dev_build();             // app_version() is not a clean x.y.z (ffsm::is_dev_version in project.h): test tools show only then
const char* game_id();           // title id of the game, e.g. "0100B3600AE9A000" (backup folder name, like JKSV)
const char* output_dir_label();  // for messages: "sdmc:/switch/ffsm/<app id>/" (PC: "pc_sdmc/switch/ffsm/<app id>/")

}  // namespace ffsm::platform
