#pragma once
// Worker-thread side of terrain streaming: download (or read from cache), decode, and mesh one tile.
// Pure CPU work; the GPU upload happens later on the main thread.

#include <cstdint>
#include <string>
#include <vector>

#include "core/geo.hpp"
#include "core/heightfield.hpp"
#include "core/terrain_mesh.hpp"
#include "platform/tile_cache.hpp"

namespace app {

// One ring of terrain detail around the focus point.
struct LayerSpec {
    int zoom = 12;          // terrain tile zoom level
    int radius = 2;         // tiles each side of the centre tile
    int stride = 1;         // keep every stride-th height sample (1 = full 256x256 detail)
    int imagery_delta = 1;  // imagery zoom = zoom + delta (each extra level = 2x sharper, 4x the requests)
    float skirt_m = 60.0f;
};

struct TileKey {
    int layer = 0;
    geo::TileId id;
    friend bool operator==(const TileKey&, const TileKey&) = default;
};

struct TileKeyHash {
    std::size_t operator()(const TileKey& k) const noexcept { return geo::TileIdHash{}(k.id) * 31u + static_cast<std::size_t>(k.layer); }
};

struct LoadedTile {
    TileKey key;
    bool ok = false;
    std::string error;
    terrain::Heightfield heightfield;
    terrain::TerrainMeshData mesh;
    std::vector<std::uint8_t> image;  // square RGB8, row 0 = north
    int image_size = 0;
    bool imagery_fallback = false;    // no satellite imagery available here; coloured by height instead
};

std::string terrain_url(const geo::TileId& t);
std::string imagery_url(const geo::TileId& t);

LoadedTile load_tile(platform::TileCache& cache, const TileKey& key, const LayerSpec& spec);

}  // namespace app
