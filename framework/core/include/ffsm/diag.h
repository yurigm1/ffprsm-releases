// SPDX-License-Identifier: MIT
// Diagnostics bundle: crash/fatal reports + the app log, zipped for upload.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ffsm {

struct DiagFile {
    std::string zip_name;  // path inside the zip, e.g. "crash_reports/xxx.log"
    std::vector<uint8_t> data;
};

// How the platform exposes the SD card. Paths are relative to the SD root, e.g. "atmosphere/crash_reports".
struct SdAccess {
    std::function<bool(const std::string& dir, std::vector<std::string>& names)> list;  // regular files only
    std::function<bool(const std::string& path, std::vector<uint8_t>& data)> read;
    std::function<bool(const std::string& dir, std::vector<std::string>& names)> list_dirs;  // sub-directories only (optional)
    std::function<bool(const std::string& path)> remove;  // delete one file (optional; only used by clear_reports)
    // Optional, for apps that install files (FFSM Hub). All paths relative to the SD root.
    std::function<bool(const std::string& path, const std::vector<uint8_t>& data, std::string& err)> write;  // creates folders, re-reads to verify
    std::function<bool(const std::string& from, const std::string& to)> rename;  // fails when `to` exists (FAT): remove or rename it first
    std::function<bool(const std::string& path)> mkdirs;
};

// Seconds since 1970-01-01 for a UTC date and time (used to compare with the timestamp in report file names).
int64_t utc_epoch(int y, int mo, int d, int h, int mi, int s);

// Deletes the Atmosphere crash/fatal report files (*.log in crash_reports and fatal_reports, *.bin in fatal_errors; never
// sub-directories such as dumps, never anything else). summary: "removed N report files" (+ ", M could not be deleted").
// False if the platform cannot delete at all, or if any delete failed.
bool clear_reports(const SdAccess& sd, std::string& summary);

// The newest Switch album screenshots (Nintendo/Album/YYYY/MM/DD/*.jpg), as "album/<name>" zip entries.
// Only on request: collect_diagnostics never includes them.
std::vector<DiagFile> collect_album(const SdAccess& sd, std::string& summary, size_t max_images = 6, size_t max_total_bytes = 4u << 20);

// Gathers the newest crash/fatal reports (no memory dumps) and the app log. summary receives a one-line description.
// min_epoch > 0: crash and fatal reports whose file name timestamp (UTC unix time) is older are left out; fatal_errors
// files carry no timestamp and are limited to the 5 newest names.
std::vector<DiagFile> collect_diagnostics(const SdAccess& sd, std::string& summary, size_t max_files = 60,
                                          size_t max_total_bytes = 8u << 20, int64_t min_epoch = 0);

// Zip entry of a save file in the bundle: "saves/<file>" in a single-title project, "saves/<TITLE_ID>/<file>" in a multi-title one.
std::string diag_save_zip_name(bool multi_title, const std::string& title_id, const std::string& file);

// What the bundle holds per game (multi-title projects): shown in info.txt and the upload summary.
struct DiagTitleSaves {
    std::string title;           // short name, "FF III"
    size_t files = 0;            // save files included
    std::string skipped_reason;  // non-empty = this game's saves are not in the bundle ("no save data")
};
// "saves included: FF I (23 files), FF II (11 files)\nsaves skipped: FF III (no save data)\n" (lines only when non-empty).
std::string diag_saves_info(const std::vector<DiagTitleSaves>& per_title);

std::vector<uint8_t> build_diag_zip(const std::vector<DiagFile>& files, uint16_t dos_date, uint16_t dos_time);

// "diag-YYYYMMDD-HHMMSS-<version>.zip" with the version reduced to safe characters.
std::string diag_zip_name(const std::string& version, int y, int mo, int d, int h, int mi, int s);

}  // namespace ffsm
