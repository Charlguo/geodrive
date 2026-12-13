#include "platform/tile_cache.hpp"

#include <system_error>

#include "platform/paths.hpp"

namespace platform {

namespace fs = std::filesystem;

TileCache::TileCache(fs::path dir, HttpClient& http) : dir_(std::move(dir)), http_(http) {
    std::error_code ec;
    fs::create_directories(dir_, ec);
}

FetchResult TileCache::fetch(const std::string& key, const std::string& url) {
    FetchResult r;
    const fs::path file = dir_ / fs::path(key);
    fs::path missing_marker = file;
    missing_marker += ".missing";

    std::error_code ec;
    if (fs::exists(missing_marker, ec)) {
        r.missing = true;
        r.from_cache = true;
        r.error = "not available (cached 404)";
        return r;
    }
    if (read_file(file, r.bytes) && !r.bytes.empty()) {
        r.ok = true;
        r.from_cache = true;
        return r;
    }

    HttpResponse res = http_.get(url);
    if (!res.error.empty()) {
        r.error = res.error;
        return r;
    }
    if (res.status == 404) {
        write_file_atomic(missing_marker, {});
        r.missing = true;
        r.error = "HTTP 404";
        return r;
    }
    if (res.status != 200 || res.body.empty()) {
        r.error = "HTTP " + std::to_string(res.status);
        return r;
    }
    write_file_atomic(file, res.body);
    r.bytes = std::move(res.body);
    r.ok = true;
    return r;
}

}  // namespace platform
