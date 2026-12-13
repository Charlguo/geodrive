#include "app/tile_loader.hpp"

#include <algorithm>
#include <cstring>
#include <iterator>

#include <stb_image.h>

namespace app {

namespace {

constexpr int kTilePixels = 256;
constexpr int kMaxImageryZoom = 14;

// Terrain: AWS Open Data "Terrain Tiles" in terrarium encoding.
constexpr const char* kTerrainUrl = "https://s3.amazonaws.com/elevation-tiles-prod/terrarium/";
// Imagery: Sentinel-2 cloudless 2020 by EOX IT Services GmbH (Web Mercator WMTS, row/column order).
constexpr const char* kImageryUrl = "https://tiles.maps.eox.at/wmts/1.0.0/s2cloudless-2020_3857/default/g/";

std::string zxy(const geo::TileId& t) {
    return std::to_string(t.z) + "/" + std::to_string(t.x) + "/" + std::to_string(t.y);
}
std::string zyx(const geo::TileId& t) {
    return std::to_string(t.z) + "/" + std::to_string(t.y) + "/" + std::to_string(t.x);
}

struct Image {
    unsigned char* pixels = nullptr;
    int w = 0;
    int h = 0;
    explicit Image(const std::vector<std::uint8_t>& bytes) {
        int comp = 0;
        pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &comp, 3);
    }
    ~Image() {
        if (pixels) stbi_image_free(pixels);
    }
    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;
    bool valid(int size) const { return pixels && w == size && h == size; }
};

// Colour a tile by elevation when no satellite imagery exists (polar regions, server gaps).
std::vector<std::uint8_t> elevation_colours(const std::vector<float>& heights) {
    struct Stop {
        float h;
        float r, g, b;
    };
    static constexpr Stop stops[] = {
        {-500.f, 0.18f, 0.28f, 0.42f}, {0.f, 0.30f, 0.40f, 0.45f},   {1.f, 0.36f, 0.45f, 0.26f},
        {800.f, 0.47f, 0.46f, 0.30f},  {2000.f, 0.50f, 0.45f, 0.40f}, {3200.f, 0.92f, 0.93f, 0.95f},
    };
    std::vector<std::uint8_t> out(heights.size() * 3);
    for (std::size_t i = 0; i < heights.size(); ++i) {
        const float h = heights[i];
        Stop c = stops[0];
        for (std::size_t s = 1; s < std::size(stops); ++s) {
            if (h <= stops[s].h) {
                const float t = std::clamp((h - stops[s - 1].h) / (stops[s].h - stops[s - 1].h), 0.0f, 1.0f);
                c = {h, stops[s - 1].r + (stops[s].r - stops[s - 1].r) * t, stops[s - 1].g + (stops[s].g - stops[s - 1].g) * t,
                     stops[s - 1].b + (stops[s].b - stops[s - 1].b) * t};
                break;
            }
            c = stops[s];
        }
        out[i * 3 + 0] = static_cast<std::uint8_t>(c.r * 255.0f);
        out[i * 3 + 1] = static_cast<std::uint8_t>(c.g * 255.0f);
        out[i * 3 + 2] = static_cast<std::uint8_t>(c.b * 255.0f);
    }
    return out;
}

}  // namespace

std::string terrain_url(const geo::TileId& t) { return kTerrainUrl + zxy(t) + ".png"; }
std::string imagery_url(const geo::TileId& t) { return kImageryUrl + zyx(t) + ".jpg"; }

LoadedTile load_tile(platform::TileCache& cache, const TileKey& key, const LayerSpec& spec) {
    LoadedTile out;
    out.key = key;
    const geo::TileId& t = key.id;

    // 1. Elevation.
    const platform::FetchResult terrain = cache.fetch("terrarium/" + zxy(t) + ".png", terrain_url(t));
    if (!terrain.ok) {
        out.error = "terrain " + zxy(t) + ": " + terrain.error;
        return out;
    }
    std::vector<float> heights(static_cast<std::size_t>(kTilePixels) * kTilePixels);
    {
        const Image img(terrain.bytes);
        if (!img.valid(kTilePixels)) {
            out.error = "terrain " + zxy(t) + ": could not decode PNG";
            return out;
        }
        for (std::size_t i = 0; i < heights.size(); ++i) {
            const unsigned char* p = img.pixels + i * 3;
            heights[i] = terrain::decode_terrarium(p[0], p[1], p[2]);
        }
    }

    const double size = geo::tile_size_m(t.z);
    const geo::Mercator nw = geo::tile_north_west(t);
    const double centre_lat = geo::to_latlon({nw.x + size / 2, nw.y - size / 2}).lat_deg;
    out.heightfield = terrain::Heightfield::from_pixel_centres(heights, kTilePixels, spec.stride, size);
    out.mesh = terrain::build_terrain_mesh(out.heightfield, geo::ground_scale(centre_lat), spec.skirt_m);

    // 2. Imagery: stitch 2^delta x 2^delta sub-tiles into one texture.
    const int imagery_zoom = std::min(t.z + spec.imagery_delta, kMaxImageryZoom);
    const int sub = 1 << (imagery_zoom - t.z);
    const int size_px = kTilePixels * sub;
    out.image.assign(static_cast<std::size_t>(size_px) * size_px * 3, 0);
    out.image_size = size_px;
    bool missing = false;
    for (int sy = 0; sy < sub && !missing; ++sy) {
        for (int sx = 0; sx < sub && !missing; ++sx) {
            const geo::TileId it{imagery_zoom, t.x * sub + sx, t.y * sub + sy};
            const platform::FetchResult r = cache.fetch("s2cloudless-2020/" + zyx(it) + ".jpg", imagery_url(it));
            if (r.missing) {
                missing = true;
                break;
            }
            if (!r.ok) {
                out.error = "imagery " + zyx(it) + ": " + r.error;
                return out;  // transient failure: retry the whole tile later
            }
            const Image img(r.bytes);
            if (!img.valid(kTilePixels)) {
                missing = true;
                break;
            }
            for (int row = 0; row < kTilePixels; ++row) {
                std::uint8_t* dst = out.image.data() + ((static_cast<std::size_t>(sy) * kTilePixels + row) * size_px + static_cast<std::size_t>(sx) * kTilePixels) * 3;
                std::memcpy(dst, img.pixels + static_cast<std::size_t>(row) * kTilePixels * 3, kTilePixels * 3);
            }
        }
    }
    if (missing) {
        out.image = elevation_colours(heights);
        out.image_size = kTilePixels;
        out.imagery_fallback = true;
    }

    out.ok = true;
    return out;
}

}  // namespace app
