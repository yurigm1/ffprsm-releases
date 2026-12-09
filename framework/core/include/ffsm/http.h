// SPDX-License-Identifier: MIT
// Minimal HTTP types shared by the portable core and the platform layer.
#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace ffsm {

struct HttpRequest {
    std::string method;  // "PUT", "GET"...
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    bool follow_redirects = false;  // GET of a GitHub release asset (a 302 to the CDN); at most 5 hops, HTTPS only
};

struct HttpResponse {
    long status = 0;     // 0 = transport failure, see error
    std::string body;
    std::string error;   // transport error text (DNS, TLS, timeout...)
    std::string etag;    // the ETag header of the final response ("" when none): send it back as If-None-Match to revalidate (304 = unchanged)
};

using HttpFn = std::function<HttpResponse(const HttpRequest&)>;

}  // namespace ffsm
