#include "core/geo.hpp"

#include <algorithm>
#include <cmath>

namespace geo {

namespace {
constexpr double kDegToRad = kPi / 180.0;
constexpr double kRadToDeg = 180.0 / kPi;
}  // namespace

Mercator to_mercator(LatLon p) {
    const double lat = std::clamp(p.lat_deg, -kMaxLatitudeDeg, kMaxLatitudeDeg) * kDegToRad;
    const double lon = p.lon_deg * kDegToRad;
    return {kEarthRadiusM * lon, kEarthRadiusM * std::log(std::tan(kPi / 4.0 + lat / 2.0))};
}

LatLon to_latlon(Mercator m) {
    const double lon = m.x / kEarthRadiusM;
    const double lat = 2.0 * std::atan(std::exp(m.y / kEarthRadiusM)) - kPi / 2.0;
    return {lat * kRadToDeg, lon * kRadToDeg};
}

double ground_scale(double lat_deg) {
    return std::cos(std::clamp(lat_deg, -kMaxLatitudeDeg, kMaxLatitudeDeg) * kDegToRad);
}

std::size_t TileIdHash::operator()(const TileId& t) const noexcept {
    std::size_t h = static_cast<std::size_t>(t.z);
    h = h * 1000003u ^ static_cast<std::size_t>(t.x);
    h = h * 1000003u ^ static_cast<std::size_t>(t.y);
    return h;
}

int tiles_per_side(int z) { return 1 << z; }

double tile_size_m(int z) { return 2.0 * kMercatorHalfExtentM / tiles_per_side(z); }

TileCoord to_tile_coord(Mercator m, int z) {
    const double n = tiles_per_side(z);
    return {(m.x + kMercatorHalfExtentM) / (2.0 * kMercatorHalfExtentM) * n,
            (kMercatorHalfExtentM - m.y) / (2.0 * kMercatorHalfExtentM) * n};
}

TileId tile_containing(Mercator m, int z) {
    const TileCoord c = to_tile_coord(m, z);
    const int n = tiles_per_side(z);
    const int x = wrap_tile_x(static_cast<int>(std::floor(c.x)), z);
    const int y = std::clamp(static_cast<int>(std::floor(c.y)), 0, n - 1);
    return {z, x, y};
}

Mercator tile_north_west(TileId t) {
    const double size = tile_size_m(t.z);
    return {-kMercatorHalfExtentM + t.x * size, kMercatorHalfExtentM - t.y * size};
}

int wrap_tile_x(int x, int z) {
    const int n = tiles_per_side(z);
    return ((x % n) + n) % n;
}

bool is_valid(TileId t) {
    if (t.z < 0 || t.z > 22) return false;
    const int n = tiles_per_side(t.z);
    return t.x >= 0 && t.x < n && t.y >= 0 && t.y < n;
}

double wrapped_dx(double a, double b) {
    constexpr double world = 2.0 * kMercatorHalfExtentM;
    double d = std::fmod(a - b, world);
    if (d > kMercatorHalfExtentM) d -= world;
    if (d < -kMercatorHalfExtentM) d += world;
    return d;
}

WorldFrame WorldFrame::centred_on(LatLon p) {
    WorldFrame f;
    f.ref = geo::to_mercator(p);
    f.k = ground_scale(p.lat_deg);
    return f;
}

Mercator WorldFrame::to_mercator(double wx, double wz) const {
    double x = ref.x + wx / k;
    constexpr double world = 2.0 * kMercatorHalfExtentM;
    if (x >= kMercatorHalfExtentM) x -= world;
    if (x < -kMercatorHalfExtentM) x += world;
    return {x, ref.y - wz / k};
}

LatLon WorldFrame::to_latlon(double wx, double wz) const { return geo::to_latlon(to_mercator(wx, wz)); }

}  // namespace geo
