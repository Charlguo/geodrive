#include "platform/http.hpp"

#include <iterator>
#include <string>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

namespace platform {

namespace {

constexpr const wchar_t* kUserAgent = L"geodrive/0.1";

class Handle {
public:
    explicit Handle(HINTERNET h = nullptr) : h_(h) {}
    ~Handle() {
        if (h_) WinHttpCloseHandle(h_);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HINTERNET get() const { return h_; }
    explicit operator bool() const { return h_ != nullptr; }

private:
    HINTERNET h_;
};

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

std::string last_error(const char* what) { return std::string(what) + " failed (WinHTTP error " + std::to_string(GetLastError()) + ")"; }

}  // namespace

struct HttpClient::Impl {
    HINTERNET session = nullptr;
};

HttpClient::HttpClient() : impl_(std::make_unique<Impl>()) {
    impl_->session = WinHttpOpen(kUserAgent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                 WINHTTP_NO_PROXY_BYPASS, 0);
    if (impl_->session) WinHttpSetTimeouts(impl_->session, 10000, 10000, 15000, 30000);
}

HttpClient::~HttpClient() {
    if (impl_->session) WinHttpCloseHandle(impl_->session);
}

HttpResponse HttpClient::get(const std::string& url) {
    HttpResponse res;
    if (!impl_->session) {
        res.error = "WinHttpOpen failed";
        return res;
    }

    const std::wstring wurl = widen(url);
    wchar_t host[256] = {};
    wchar_t path[2048] = {};
    wchar_t extra[1024] = {};
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    uc.lpszExtraInfo = extra;
    uc.dwExtraInfoLength = static_cast<DWORD>(std::size(extra));
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
        res.error = last_error("WinHttpCrackUrl");
        return res;
    }
    const std::wstring object = std::wstring(path) + extra;

    Handle connection(WinHttpConnect(impl_->session, host, uc.nPort, 0));
    if (!connection) {
        res.error = last_error("WinHttpConnect");
        return res;
    }
    const DWORD flags = uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    Handle request(WinHttpOpenRequest(connection.get(), L"GET", object.c_str(), nullptr, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!request) {
        res.error = last_error("WinHttpOpenRequest");
        return res;
    }
    if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr)) {
        res.error = last_error("HTTP request");
        return res;
    }

    DWORD status = 0;
    DWORD status_size = sizeof(status);
    WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size, WINHTTP_NO_HEADER_INDEX);
    res.status = static_cast<int>(status);

    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request.get(), &available)) {
            res.error = last_error("WinHttpQueryDataAvailable");
            return res;
        }
        if (available == 0) break;
        const std::size_t offset = res.body.size();
        res.body.resize(offset + available);
        DWORD read = 0;
        if (!WinHttpReadData(request.get(), res.body.data() + offset, available, &read)) {
            res.error = last_error("WinHttpReadData");
            return res;
        }
        res.body.resize(offset + read);
    }
    return res;
}

}  // namespace platform
