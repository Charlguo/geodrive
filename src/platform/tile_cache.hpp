#pragma once
// Download-once file cache: returns bytes from disk if present, otherwise downloads and saves them.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "platform/http.hpp"

namespace platform {

struct FetchResult {
    std::vector<std::uint8_t> bytes;
    bool ok = false;
    bool missing = false;  // the server says this file does not exist (cached so we stop asking)
    bool from_cache = false;
    std::string error;
};

class TileCache {
public:
    TileCache(std::filesystem::path dir, HttpClient& http);

    // `key` is a relative path inside the cache folder, e.g. "terrarium/12/687/1583.png".
    FetchResult fetch(const std::string& key, const std::string& url);

    const std::filesystem::path& dir() const { return dir_; }

private:
    std::filesystem::path dir_;
    HttpClient& http_;
};

}  // namespace platform
