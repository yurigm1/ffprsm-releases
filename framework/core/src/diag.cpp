// SPDX-License-Identifier: MIT
#include "ffsm/diag.h"
#include "ffsm/project.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

#include "ffsm/zip.h"

namespace ffsm {
namespace {

bool ends_with(const std::string& s, const char* suf) {
    size_t n = std::char_traits<char>::length(suf);
    return s.size() >= n && s.compare(s.size() - n, n, suf) == 0;
}

struct Source { const char* dir; const char* zip_dir; const char* suffix; size_t per_dir_cap; };

}  // namespace

int64_t utc_epoch(int y, int mo, int d, int h, int mi, int s) {
    // days from civil (Howard Hinnant)
    y -= mo <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const int64_t yoe = y - era * 400;
    const int64_t doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const int64_t days = era * 146097 + doe - 719468;
    return days * 86400 + h * 3600 + mi * 60 + s;
}

bool clear_reports(const SdAccess& sd, std::string& summary) {
    static const Source sources[] = {
        {"atmosphere/crash_reports", "", ".log", 0},
        {"atmosphere/fatal_reports", "", ".log", 0},
        {"atmosphere/fatal_errors", "", ".bin", 0},
    };
    if (!sd.remove || !sd.list) { summary = "This platform cannot delete files."; return false; }
    int removed = 0, failed = 0;
    for (const Source& s : sources) {
        std::vector<std::string> names;
        if (!sd.list(s.dir, names)) continue;
        for (const auto& n : names) {
            if (!ends_with(n, s.suffix)) continue;
            if (sd.remove(std::string(s.dir) + "/" + n)) ++removed; else ++failed;
        }
    }
    summary = "removed " + std::to_string(removed) + " report files" + (failed ? ", " + std::to_string(failed) + " could not be deleted" : "");
    return failed == 0;
}

std::vector<DiagFile> collect_diagnostics(const SdAccess& sd, std::string& summary, size_t max_files, size_t max_total, int64_t min_epoch) {
    static const std::string logs = project::app_dir() + "/logs";  // this app's own log (and the rotated .old)
    static const Source sources[] = {
        {"atmosphere/crash_reports", "crash_reports", ".log", 30},
        {"atmosphere/fatal_reports", "fatal_reports", ".log", 30},
        {"atmosphere/fatal_errors", "fatal_errors", ".bin", 5},
        {logs.c_str(), "logs", ".log", 4},
        {logs.c_str(), "logs", ".old", 4},
    };
    std::vector<DiagFile> out;
    size_t total = 0;
    int counts[5] = {0, 0, 0, 0, 0};
    for (size_t si = 0; si < sizeof(sources) / sizeof(sources[0]); ++si) {
        const Source& s = sources[si];
        std::vector<std::string> names;
        if (!sd.list || !sd.list(s.dir, names)) continue;
        std::sort(names.begin(), names.end(), std::greater<std::string>());  // report names start with a timestamp: newest first
        size_t taken = 0;
        for (const auto& n : names) {
            if (!ends_with(n, s.suffix) || taken >= s.per_dir_cap || out.size() >= max_files) continue;
            if (min_epoch > 0 && si < 2 && std::atoll(n.c_str()) < min_epoch) continue;  // too old (names start with the UTC time)
            std::vector<uint8_t> data;
            if (!sd.read(std::string(s.dir) + "/" + n, data) || data.size() > (512u << 10)) continue;
            if (total + data.size() > max_total) continue;
            total += data.size();
            out.push_back({std::string(s.zip_dir) + "/" + n, std::move(data)});
            ++taken;
            ++counts[si < 4 ? si : 3];
        }
    }
    char buf[200];
    std::snprintf(buf, sizeof(buf), "%d crash reports, %d fatal reports, %d fatal error files, %d log files (%zu KB)",
                  counts[0], counts[1], counts[2], counts[3], total / 1024);
    summary = buf;
    return out;
}

std::vector<DiagFile> collect_album(const SdAccess& sd, std::string& summary, size_t max_images, size_t max_total) {
    std::vector<DiagFile> out;
    size_t total = 0;
    auto newest_first = [&](const std::string& dir, bool dirs) {
        std::vector<std::string> v;
        auto& f = dirs ? sd.list_dirs : sd.list;
        if (f) f(dir, v);
        std::sort(v.begin(), v.end(), std::greater<std::string>());
        return v;
    };
    const std::string root = "Nintendo/Album";
    for (const auto& y : newest_first(root, true))
        for (const auto& m : newest_first(root + "/" + y, true))
            for (const auto& d : newest_first(root + "/" + y + "/" + m, true)) {
                const std::string dir = root + "/" + y + "/" + m + "/" + d;
                for (const auto& n : newest_first(dir, false)) {
                    if (out.size() >= max_images) goto done;
                    if (!ends_with(n, ".jpg") && !ends_with(n, ".png")) continue;
                    std::vector<uint8_t> data;
                    if (!sd.read(dir + "/" + n, data) || data.size() > (2u << 20) || total + data.size() > max_total) continue;
                    total += data.size();
                    out.push_back({"album/" + n, std::move(data)});
                }
            }
done:
    summary = std::to_string(out.size()) + " screenshots (" + std::to_string(total / 1024) + " KB)";
    if (out.empty()) summary += ", none found under Nintendo/Album (SD, emuMMC or system memory)";
    return out;
}

std::vector<uint8_t> build_diag_zip(const std::vector<DiagFile>& files, uint16_t dd, uint16_t dt) {
    std::vector<ZipEntry> z;
    for (const auto& f : files) z.push_back({f.zip_name, f.data});
    return make_zip(z, dd, dt);
}

std::string diag_zip_name(const std::string& version, int y, int mo, int d, int h, int mi, int s) {
    std::string v;
    for (unsigned char c : version) v += (std::isalnum(c) || c == '.' || c == '_' || c == '-') ? static_cast<char>(c) : '-';
    char b[64];
    std::snprintf(b, sizeof(b), "diag-%04d%02d%02d-%02d%02d%02d-", y, mo, d, h, mi, s);
    return std::string(b) + v + ".zip";
}

std::string diag_save_zip_name(bool multi_title, const std::string& title_id, const std::string& file) {
    return multi_title ? "saves/" + title_id + "/" + file : "saves/" + file;
}

std::string diag_saves_info(const std::vector<DiagTitleSaves>& per_title) {
    std::string inc, skip;
    for (const auto& t : per_title) {
        if (t.skipped_reason.empty()) inc += (inc.empty() ? "" : ", ") + t.title + " (" + std::to_string(t.files) + (t.files == 1 ? " file)" : " files)");
        else skip += (skip.empty() ? "" : ", ") + t.title + " (" + t.skipped_reason + ")";
    }
    std::string out;
    if (!inc.empty()) out += "saves included: " + inc + "\n";
    if (!skip.empty()) out += "saves skipped: " + skip + "\n";
    return out;
}

}  // namespace ffsm

namespace ffsm {

std::string format_title_status(const std::vector<TitleStatus>& titles) {
    std::string o = "=== Supported Titles Status ===\n";
    for (const auto& t : titles) {
        o += "[" + t.name + " - " + t.id + "]\n";
        if (!t.install_known) {
            o += "  Base installed: unknown\n";
        } else if (!t.install.base) {
            o += "  Base installed: NO\n";
        } else {
            o += "  Base installed: YES (Storage: " + (t.install.storage.empty() ? std::string("unknown") : t.install.storage) +
                 ", Version: " + std::to_string(t.install.base_version) + ")\n";
            char upd[24];
            std::snprintf(upd, sizeof(upd), "%016llX", static_cast<unsigned long long>(std::strtoull(t.id.c_str(), nullptr, 16) | 0x800ull));
            o += std::string("  Update Title ID: ") + upd + "\n";
            o += t.install.update ? "  Update installed: YES (Version: " + std::to_string(t.install.update_version) + ")\n"
                                  : std::string("  Update installed: NO\n");
            o += "  DLCs installed: " + (t.install.dlc > 0 ? std::to_string(t.install.dlc) : std::string("None")) + "\n";
        }
        if (t.save_state < 0) o += "  Save data present: unknown\n";
        else if (t.save_state == 0) o += "  Save data present: NO\n";
        else o += "  Save data present: YES (" + std::to_string(t.save_files) + " files, " + std::to_string((t.save_bytes + 1023) / 1024) + " KB)\n";
        o += "\n";
    }
    return o;
}

}  // namespace ffsm
