// SPDX-License-Identifier: MIT
#include "ffsm/relay.h"

namespace ffsm {

bool valid_contact_email(const std::string& email) {
    if (email.size() < 3 || email.size() > 120) return false;
    size_t at = std::string::npos;
    for (size_t i = 0; i < email.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(email[i]);
        if (c <= 0x20 || c >= 0x7F || c == '"' || c == '\\') return false;
        if (c == '@') {
            if (at != std::string::npos) return false;
            at = i;
        }
    }
    return at != std::string::npos && at > 0 && at + 1 < email.size();
}

std::string strip_header_text(const std::string& text, size_t max_len) {
    std::string out;
    for (unsigned char c : text) {
        if (c < 0x20 || c == 0x7F) continue;
        out += static_cast<char>(c);
    }
    size_t b = 0, e = out.size();
    while (b < e && out[b] == ' ') ++b;
    while (e > b && out[e - 1] == ' ') --e;
    out = out.substr(b, e - b);
    if (out.size() > max_len) out.resize(max_len);
    return out;
}

bool relay_url_ok(const std::string& url) {
    if (url.compare(0, 8, "https://") == 0) return url.size() > 8;
    for (const char* loop : {"http://127.0.0.1", "http://localhost"}) {
        const std::string p = loop;
        if (url.compare(0, p.size(), p) == 0 && (url.size() == p.size() || url[p.size()] == ':' || url[p.size()] == '/')) return true;
    }
    return false;
}

HttpRequest build_relay_request(const std::string& url, const std::string& signature, const std::string& app_id,
                                const std::string& app_version, const std::string& email, const std::vector<uint8_t>& zip) {
    HttpRequest rq;
    rq.method = "POST";
    rq.url = url;
    rq.headers = {{"Content-Type", "application/zip"},
                  {"X-App-ID", strip_header_text(app_id, 64)},
                  {"X-App-Version", strip_header_text(app_version, 64)},
                  {"X-App-Signature", strip_header_text(signature, 128)}};
    if (valid_contact_email(email)) rq.headers.push_back({"X-Report-Email", strip_header_text(email, 120)});
    rq.body.assign(reinterpret_cast<const char*>(zip.data()), zip.size());
    return rq;
}

std::string relay_failure_text(long status, const std::string& transport_error) {
    switch (status) {
        case 0: return "network error: " + (transport_error.empty() ? std::string("no response") : transport_error);
        case 400: return "the relay did not accept the file (400, not a zip)";
        case 403: return "the relay refused this app (403, bad signature)";
        case 413: return "the zip is too large for the relay (413, limit 25 MB)";
        case 500: return "the relay had an internal error (500)";
        default: return "the relay answered HTTP " + std::to_string(status);
    }
}

RelayReply relay_send(const HttpFn& http, const std::string& url, const std::string& signature, const std::string& app_id,
                      const std::string& app_version, const std::string& email, const std::vector<uint8_t>& zip) {
    RelayReply r;
    if (!relay_url_ok(url)) { r.message = "invalid relay URL (must be https://)"; return r; }
    if (!relay_fits(zip.size())) { r.status = 413; r.message = relay_failure_text(413, ""); return r; }
    const HttpResponse rs = http(build_relay_request(url, signature, app_id, app_version, email, zip));
    r.status = rs.status;
    if (rs.status == 200) {
        r.ok = true;
        const size_t k = rs.body.find("\"file\"");
        if (k != std::string::npos) {
            const size_t q1 = rs.body.find('"', rs.body.find(':', k) + 1);
            const size_t q2 = q1 == std::string::npos ? q1 : rs.body.find('"', q1 + 1);
            if (q2 != std::string::npos) r.file = rs.body.substr(q1 + 1, q2 - q1 - 1);
        }
        r.message = "Sent successfully" + (r.file.empty() ? std::string() : " (ID: " + r.file + ")") + ". Thank you!";
        return r;
    }
    r.message = relay_failure_text(rs.status, rs.error);
    return r;
}

size_t drop_optional_files(std::vector<DiagFile>& files) {
    size_t removed = 0;
    for (size_t i = files.size(); i-- > 0;) {
        const std::string& n = files[i].zip_name;
        if (n.compare(0, 6, "saves/") == 0 || n.compare(0, 6, "album/") == 0) {
            files.erase(files.begin() + static_cast<long>(i));
            ++removed;
        }
    }
    return removed;
}

}  // namespace ffsm
