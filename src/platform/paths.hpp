#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace platform {

// Per-user cache folder, outside any synced folder: %LOCALAPPDATA%\geodrive\cache.
std::filesystem::path default_cache_dir();

bool read_file(const std::filesystem::path& path, std::vector<std::uint8_t>& out);

// Writes to a temporary file and renames it, so readers never see a half-written file.
bool write_file_atomic(const std::filesystem::path& path, const std::vector<std::uint8_t>& data);

}  // namespace platform
