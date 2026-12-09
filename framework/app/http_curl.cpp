// SPDX-License-Identifier: MIT
// platform::http_request on top of libcurl. Shared by the PC and Switch builds.
// TLS certificates are always verified (the CA bundle ships in romfs on the Switch).
#include <curl/curl.h>

#include <atomic>
#include <mutex>

#include "ffsm/platform.h"

namespace ffsm::platform {
namespace {
std::atomic<bool> g_curl_inited{false};
size_t sink(char* p, size_t sz, size_t n, void* user) {
    static_cast<std::string*>(user)->append(p, sz * n);
    return sz * n;
}
// Keeps the ETag of the final response (a new status line, e.g. after a redirect, starts over).
size_t header_sink(char* p, size_t sz, size_t n, void* user) {
    auto* etag = static_cast<std::string*>(user);
    const std::string line(p, sz * n);
    if (line.compare(0, 5, "HTTP/") == 0) etag->clear();
    else if (line.size() > 5 && (line[0] == 'E' || line[0] == 'e') && (line[1] == 'T' || line[1] == 't') && (line[2] == 'a' || line[2] == 'A') &&
             (line[3] == 'g' || line[3] == 'G') && line[4] == ':') {
        size_t b = 5, e = line.size();
        while (b < e && (line[b] == ' ' || line[b] == '\t')) ++b;
        while (e > b && (line[e - 1] == '\r' || line[e - 1] == '\n' || line[e - 1] == ' ')) --e;
        *etag = line.substr(b, e - b);
    }
    return sz * n;
}
}  // namespace

HttpResponse http_request(const HttpRequest& rq) {
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); g_curl_inited = true; });

    HttpResponse rs;
    CURL* c = curl_easy_init();
    if (!c) { rs.error = "curl init failed"; return rs; }
    curl_slist* hdrs = nullptr;
    for (const auto& h : rq.headers) hdrs = curl_slist_append(hdrs, (h.first + ": " + h.second).c_str());

    curl_easy_setopt(c, CURLOPT_URL, rq.url.c_str());
    curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, rq.method.c_str());
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, hdrs);
    if (!rq.body.empty()) {
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, rq.body.data());
        curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, static_cast<long>(rq.body.size()));
    }
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, sink);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &rs.body);
    curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, header_sink);
    curl_easy_setopt(c, CURLOPT_HEADERDATA, &rs.etag);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
    // 90 s, plus 1 s per 40 KiB of request body (a Diagnostics bundle with every game's saves is several MB: assume at least ~320 kbit/s
    // upstream), at most 10 minutes.
    long timeout = 90L + static_cast<long>(rq.body.size() / (40u * 1024u));
    if (timeout > 600L) timeout = 600L;
    curl_easy_setopt(c, CURLOPT_TIMEOUT, timeout);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, rq.follow_redirects ? 1L : 0L);
    if (rq.follow_redirects) {
        curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
        curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
    }
#ifdef __SWITCH__
    curl_easy_setopt(c, CURLOPT_CAINFO, "romfs:/cacert.pem");
#endif
    CURLcode rc = curl_easy_perform(c);
    if (rc != CURLE_OK) rs.error = curl_easy_strerror(rc);
    else curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &rs.status);
    curl_slist_free_all(hdrs);
    curl_easy_cleanup(c);
    return rs;
}

void http_shutdown() {
    if (g_curl_inited.exchange(false)) curl_global_cleanup();
}

}  // namespace ffsm::platform
