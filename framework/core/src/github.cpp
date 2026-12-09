// SPDX-License-Identifier: MIT
#include "ffsm/github.h"
#include "ffsm/project.h"

#include <cctype>
#include <cstdio>

#include "ffsm/base64.h"

namespace ffsm {

std::string json_escape(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) { char b[8]; std::snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
                else o += static_cast<char>(c);
        }
    }
    return o;
}

static bool safe_name(const std::string& n) {
    if (n.empty() || n[0] == '.') return false;
    for (unsigned char c : n)
        if (!(std::isalnum(c) || c == '.' || c == '_' || c == '-')) return false;
    return true;
}

// Pulls "message":"..." out of a GitHub error body (best effort, for the user).
static std::string api_message(const std::string& body) {
    size_t k = body.find("\"message\"");
    if (k == std::string::npos) return "";
    size_t q = body.find('"', body.find(':', k) + 1);
    if (q == std::string::npos) return "";
    std::string out;
    for (size_t i = q + 1; i < body.size() && body[i] != '"'; ++i) {
        if (body[i] == '\\' && i + 1 < body.size()) ++i;
        out += body[i];
    }
    return out;
}

// One place for the user-facing text of a failed GitHub call.
static std::string describe_failure(long status, const std::string& body) {
    std::string detail = api_message(body);
    switch (status) {
        case 401: return "GitHub rejected the token (401). Check github_token in config.json (expired or wrong?).";
        case 403: return "GitHub refused (403). The token needs Contents: read and write on this repo" +
                         (detail.empty() ? std::string() : " [" + detail + "]");
        case 404: return "Repo or branch not found (404). Check github_repo / branch, and that the token has access to the repo.";
        case 409: case 422: return "GitHub could not store the file (" + std::to_string(status) + "): " + (detail.empty() ? "conflict" : detail);
        default: return "GitHub answered HTTP " + std::to_string(status) + (detail.empty() ? "" : ": " + detail);
    }
}

bool github_check_repo(const Config& cfg, const HttpFn& http, std::string& result) {
    if (!cfg.upload_ready()) { result = "Missing in config.json: " + cfg.upload_missing(); return false; }
    HttpRequest rq;
    rq.method = "GET";
    rq.url = cfg.api_base + "/repos/" + cfg.github_repo + "/branches/" + cfg.branch;
    rq.headers = {{"Authorization", "Bearer " + cfg.github_token},
                  {"Accept", "application/vnd.github+json"},
                  {"X-GitHub-Api-Version", "2022-11-28"},
                  {"User-Agent", project::prefixed("-save-manager")}};
    HttpResponse rs = http(rq);
    if (rs.status == 0) { result = "network error: " + (rs.error.empty() ? std::string("no response") : rs.error); return false; }
    if (rs.status == 200) {
        result = "Credentials OK: can read " + cfg.github_repo + " (branch " + cfg.branch + "). Write access is only checked when uploading.";
        return true;
    }
    result = describe_failure(rs.status, rs.body);
    return false;
}

bool github_put_file(const Config& cfg, const std::string& name, const std::vector<uint8_t>& data,
                     const std::string& message, const HttpFn& http, std::string& result) {
    if (!safe_name(name)) { result = "internal error: unsafe file name"; return false; }
    std::string path = cfg.inbox_dir.empty() ? name : cfg.inbox_dir + "/" + name;

    HttpRequest rq;
    rq.method = "PUT";
    rq.url = cfg.api_base + "/repos/" + cfg.github_repo + "/contents/" + path;
    rq.headers = {{"Authorization", "Bearer " + cfg.github_token},
                  {"Accept", "application/vnd.github+json"},
                  {"X-GitHub-Api-Version", "2022-11-28"},
                  {"User-Agent", project::prefixed("-save-manager")},
                  {"Content-Type", "application/json"}};
    std::string who;
    if (!cfg.author_name.empty() && !cfg.author_email.empty()) {
        std::string id = "{\"name\":\"" + json_escape(cfg.author_name) + "\",\"email\":\"" + json_escape(cfg.author_email) + "\"}";
        who = ",\"author\":" + id + ",\"committer\":" + id;
    }
    rq.body = "{\"message\":\"" + json_escape(message) + "\",\"content\":\"" + base64_encode(data.data(), data.size()) +
              "\",\"branch\":\"" + json_escape(cfg.branch) + "\"" + who + "}";

    HttpResponse rs = http(rq);
    if (rs.status == 0) { result = "network error: " + (rs.error.empty() ? std::string("no response") : rs.error); return false; }
    if (rs.status == 200 || rs.status == 201) { result = path; return true; }

    result = describe_failure(rs.status, rs.body);
    return false;
}

}  // namespace ffsm
