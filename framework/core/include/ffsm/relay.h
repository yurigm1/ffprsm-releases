// SPDX-License-Identifier: MIT
// Public Diagnostics: the HTTPS relay (a Cloudflare Worker that stores the zip in a private bucket and pings the maintainer) and the
// small pure helpers around it (contact e-mail check, header building, size limit, what to drop when the zip is too big).
// Platform independent: the network call goes through the HttpFn the caller passes. See framework/docs/DIAGNOSTICS.md.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "ffsm/diag.h"
#include "ffsm/http.h"

namespace ffsm {

// The relay refuses bodies over 25 MB (HTTP 413): a zip must be strictly smaller to be sent.
constexpr size_t kRelayMaxBytes = 25u * 1024u * 1024u;
inline bool relay_fits(size_t zip_bytes) { return zip_bytes < kRelayMaxBytes; }

// The optional contact e-mail: exactly one '@' with text on both sides, 3..120 printable ASCII characters, no space, no control
// character (CR/LF in particular), no '"' or '\' (it is also written into config.json and info.txt). Empty is NOT valid (= not given).
bool valid_contact_email(const std::string& email);

// Raw user text -> safe HTTP header value: control characters (CR, LF, tab...) removed, trimmed, cut to max_len.
std::string strip_header_text(const std::string& text, size_t max_len = 200);

// https://... always; http:// only for loopback (127.0.0.1 / localhost: the tests' fake relay). Anything else is refused.
bool relay_url_ok(const std::string& url);

// Content-Type, X-App-ID, X-App-Version, X-App-Signature and, only when `email` is valid, X-Report-Email. Every value is stripped.
HttpRequest build_relay_request(const std::string& url, const std::string& signature, const std::string& app_id,
                                const std::string& app_version, const std::string& email, const std::vector<uint8_t>& zip);

struct RelayReply {
    bool ok = false;
    long status = 0;       // HTTP status, 0 = transport failure
    std::string file;      // the stored object's name on success
    std::string message;   // one line for the user: success text or the reason
};
// POST the zip. Never throws; every outcome is a RelayReply.
RelayReply relay_send(const HttpFn& http, const std::string& url, const std::string& signature, const std::string& app_id,
                      const std::string& app_version, const std::string& email, const std::vector<uint8_t>& zip);
// The user-facing reason for a non-200 answer (status 0: transport error text).
std::string relay_failure_text(long status, const std::string& transport_error);

// Removes the opt-in parts (entries under "saves/" and "album/") from `files`, returns how many were removed. Used when the zip is
// over the relay limit: the reports and the log alone are small.
size_t drop_optional_files(std::vector<DiagFile>& files);

// Where the zip goes when it cannot be sent (or the user asks): "<app dir>/diagnostics/<name>". Relative to the app folder.
inline std::string diag_sd_rel_path(const std::string& zip_name) { return "diagnostics/" + zip_name; }

}  // namespace ffsm
