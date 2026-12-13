#pragma once
// Minimal blocking HTTP GET client, implemented with WinHTTP.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace platform {

struct HttpResponse {
    int status = 0;
    std::vector<std::uint8_t> body;
    std::string error;  // transport error (DNS, TLS, timeout); empty if the server answered

    bool ok() const { return error.empty() && status == 200; }
};

class HttpClient {
public:
    HttpClient();
    ~HttpClient();
    HttpClient(const HttpClient&) = delete;
    HttpClient& operator=(const HttpClient&) = delete;

    // Thread-safe: several worker threads may call get() at once.
    HttpResponse get(const std::string& url);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace platform
