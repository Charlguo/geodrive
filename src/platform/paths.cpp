#include "platform/paths.hpp"

#include <atomic>
#include <cstdlib>
#include <fstream>
#include <string>
#include <system_error>

namespace platform {

namespace fs = std::filesystem;

namespace {

fs::path env_path(const wchar_t* name) {
    wchar_t* value = nullptr;
    std::size_t len = 0;
    if (_wdupenv_s(&value, &len, name) != 0 || value == nullptr) return {};
    fs::path p(value);
    std::free(value);
    return p;
}

}  // namespace

fs::path default_cache_dir() {
    fs::path base = env_path(L"LOCALAPPDATA");
    if (base.empty()) base = fs::temp_directory_path();
    return base / "geodrive" / "cache";
}

bool read_file(const fs::path& path, std::vector<std::uint8_t>& out) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return false;
    const std::streamsize size = in.tellg();
    if (size < 0) return false;
    out.resize(static_cast<std::size_t>(size));
    in.seekg(0);
    return static_cast<bool>(in.read(reinterpret_cast<char*>(out.data()), size));
}

bool write_file_atomic(const fs::path& path, const std::vector<std::uint8_t>& data) {
    static std::atomic<unsigned> counter{0};
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    fs::path tmp = path;
    tmp += ".tmp" + std::to_string(counter.fetch_add(1));
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        if (!out) return false;
    }
    fs::rename(tmp, path, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

}  // namespace platform
