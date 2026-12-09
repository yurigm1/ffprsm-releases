// SPDX-License-Identifier: MIT
#include "ffsm/history.h"
#include "ffsm/project.h"

#include <cctype>
#include <algorithm>
#include <cstdio>

namespace ffsm {

std::string safe_path_component(const std::string& s) {
    std::string o;
    for (unsigned char c : s) o += (std::isalnum(c) || c == '.' || c == '_' || c == '-' || c == ' ') ? static_cast<char>(c) : '_';
    while (!o.empty() && (o.back() == ' ' || o.back() == '.')) o.pop_back();  // FAT drops trailing dots/spaces
    if (o.size() > 40) o.resize(40);
    return o.empty() ? "_" : o;
}

std::string format_history(const HistoryRecord& r) {
    std::string o = project::prefixed(" history 1\n");
    o += "date_utc: " + r.date_utc + "\n";
    o += "date_local: " + r.date_local + "\n";
    o += "app: " + r.app + "\n";
    o += "user: " + r.user + "\n";
    if (!r.title_id.empty()) o += "title_id: " + r.title_id + "\n";
    if (!r.title.empty()) o += "title: " + r.title + "\n";
    o += "action: " + r.action + "\n";
    o += "save_mode: " + r.mode + "\n";
    o += "source: " + r.source + "\n";
    if (!r.source_label.empty()) o += "source_label: " + r.source_label + "\n";
    o += "target: " + r.target + "\n";
    o += "backup: " + (r.backup.empty() ? std::string("-") : r.backup) + "\n";
    o += "result: " + r.result + "\n";
    o += "files: ";
    for (size_t i = 0; i < r.files.size(); ++i) o += (i ? "," : "") + r.files[i];
    o += "\n";
    if (!r.file_labels.empty()) {
        o += "file_labels: ";
        for (size_t i = 0; i < r.file_labels.size(); ++i) {
            std::string l = r.file_labels[i];
            std::replace(l.begin(), l.end(), ',', ' ');
            o += (i ? "," : "") + l;
        }
        o += "\n";
    }
    o += "changes:\n";
    for (const auto& c : r.changes) o += c + "\n";
    return o;
}

bool parse_history(const std::string& text, HistoryRecord& out) {
    HistoryRecord r;
    size_t pos = 0;
    bool first = true, in_changes = false;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        pos = nl == std::string::npos ? text.size() : nl + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (first) {
            // "<app id> history <n>": any app id is accepted, so records written before a rename still read
            const size_t sp = line.find(" history ");
            if (sp == 0 || sp == std::string::npos) return false;
            for (size_t i = 0; i < sp; ++i)
                if (!std::isalnum(static_cast<unsigned char>(line[i])) && line[i] != '_' && line[i] != '-') return false;
            first = false;
            continue;
        }
        if (in_changes) { if (!line.empty()) r.changes.push_back(line); continue; }
        if (line == "changes:") { in_changes = true; continue; }
        size_t c = line.find(": ");
        if (c == std::string::npos) continue;
        std::string k = line.substr(0, c), v = line.substr(c + 2);
        if (k == "date_utc") r.date_utc = v;
        else if (k == "date_local") r.date_local = v;
        else if (k == "app") r.app = v;
        else if (k == "user") r.user = v;
        else if (k == "title_id") r.title_id = v;
        else if (k == "title") r.title = v;
        else if (k == "action") r.action = v;
        else if (k == "save_mode") r.mode = v;
        else if (k == "source") r.source = v;
        else if (k == "source_label") r.source_label = v;
        else if (k == "target") r.target = v;
        else if (k == "backup") r.backup = v;
        else if (k == "result") r.result = v;
        else if (k == "file_labels") {
            size_t b = 0;
            while (b <= v.size()) {
                size_t e = v.find(',', b);
                r.file_labels.push_back(v.substr(b, e == std::string::npos ? std::string::npos : e - b));
                if (e == std::string::npos) break;
                b = e + 1;
            }
        }
        else if (k == "files") {
            size_t b = 0;
            while (b <= v.size()) {
                size_t e = v.find(',', b);
                std::string f = v.substr(b, e == std::string::npos ? std::string::npos : e - b);
                if (!f.empty()) r.files.push_back(f);
                if (e == std::string::npos) break;
                b = e + 1;
            }
        }
    }
    if (first) return false;
    out = r;
    return true;
}

std::string record_file_label(const HistoryRecord& r, size_t i) {
    if (i < r.file_labels.size() && !r.file_labels[i].empty()) return r.file_labels[i];
    return i < r.files.size() ? r.files[i] : std::string();
}

std::string record_source_label(const HistoryRecord& r) {
    if (!r.source_label.empty()) return r.source_label;
    return r.source.substr(0, r.source.find(' '));
}

std::string record_source_text(const HistoryRecord& r) {
    if (r.source_label.empty()) return r.source;
    const size_t sp = r.source.find(' ');
    return r.source_label + (sp == std::string::npos ? std::string() : r.source.substr(sp));
}

std::string title_id_from_backup_rel(const std::string& rel) {
    const std::string pre = "backups/";
    if (rel.compare(0, pre.size(), pre) != 0 || rel.size() < pre.size() + 16) return "";
    const std::string id = rel.substr(pre.size(), 16);
    if (rel.size() > pre.size() + 16 && rel[pre.size() + 16] != '/') return "";
    for (char c : id)
        if (!std::isxdigit(static_cast<unsigned char>(c))) return "";
    return id;
}

std::string record_title_id(const HistoryRecord& r) {
    if (!r.title_id.empty()) return r.title_id;
    return title_id_from_backup_rel(r.backup);
}

namespace {
bool is_title_folder(const std::string& n) {
    if (n.size() != 16) return false;
    for (char c : n)
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    return true;
}
void collect(const SdAccess& sd, const std::string& app_dir, const std::string& dir, const std::string& title_id, int index,
             std::vector<BackupRef>& out) {
    std::vector<std::string> names;
    if (!sd.list || !sd.list(app_dir + "/" + dir, names)) return;
    for (const auto& n : names) {
        if (n.size() < 4 || n.compare(n.size() - 4, 4, ".zip") != 0) continue;
        BackupRef b;
        b.rel = dir + "/" + n;
        b.name = n;
        b.title_id = title_id;
        b.title_index = index;
        std::vector<uint8_t> d;
        b.size = (sd.read && sd.read(app_dir + "/" + b.rel, d)) ? d.size() : 0;
        out.push_back(b);
    }
}
}  // namespace

std::vector<BackupRef> find_backups(const SdAccess& sd, const std::string& app_dir, const std::string& safe_user) {
    std::vector<BackupRef> out;
    if (!project::multi_title()) {
        collect(sd, app_dir, "backups/" + std::string(project::kTitleId) + "/" + safe_user, project::kTitleId, 0, out);
        collect(sd, app_dir, "backups/" + safe_user, "", 0, out);
    } else {
        std::vector<std::string> folders;
        if (sd.list_dirs) sd.list_dirs(app_dir + "/backups", folders);
        for (const auto& t : project::titles())  // also the configured titles when the platform cannot list folders
            if (std::find(folders.begin(), folders.end(), t.id) == folders.end()) folders.push_back(t.id);
        for (const auto& f : folders) {
            if (!is_title_folder(f)) continue;
            collect(sd, app_dir, "backups/" + f + "/" + safe_user, f, project::title_index_for_id(f), out);
        }
    }
    std::sort(out.begin(), out.end(), [](const BackupRef& a, const BackupRef& b) { return a.name > b.name; });
    return out;
}

std::string history_file_name(int y, int mo, int d, int h, int mi, int s, const std::string& action, const std::string& slot) {
    char b[48];
    std::snprintf(b, sizeof(b), "%04d%02d%02d-%02d%02d%02d_", y, mo, d, h, mi, s);
    return std::string(b) + safe_path_component(action) + "_" + safe_path_component(slot) + ".txt";
}

}  // namespace ffsm
