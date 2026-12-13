#pragma once
// Geographic math: latitude/longitude, Web Mercator (EPSG:3857), XYZ map tiles,
// and the local metric frame the simulation runs in.

#include <cstddef>

namespace geo {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kEarthRadiusM = 6378137.0;                    // WGS84 semi-major axis
inline constexpr double kMercatorHalfExtentM = kPi * kEarthRadiusM;   // 20,037,508.34 m
inline constexpr double kMaxLatitudeDeg = 85.0511287798066;           // Web Mercator limit

struct LatLon {
    double lat_deg = 0.0;
    double lon_deg = 0.0;
};

// Web Mercator metres. x grows east, y grows north.
struct Mercator {
    double x = 0.0;
    double y = 0.0;
};

Mercator to_mercator(LatLon p);
LatLon to_latlon(Mercator m);

// Ground metres per Web Mercator metre at a latitude (Mercator stretches distances by 1/cos(lat)).
double ground_scale(double lat_deg);

// XYZ ("slippy map") tile address. y is the row counted from the north edge.
struct TileId {
    int z = 0;
    int x = 0;
    int y = 0;
    friend bool operator==(const TileId&, const TileId&) = default;
};

struct TileIdHash {
    std::size_t operator()(const TileId& t) const noexcept;
};

// Fractional tile coordinates: x grows east, y grows south.
struct TileCoord {
    double x = 0.0;
    double y = 0.0;
};

int tiles_per_side(int z);
double tile_size_m(int z);  // edge length of one tile in Mercator metres
TileCoord to_tile_coord(Mercator m, int z);
TileId tile_containing(Mercator m, int z);
Mercator tile_north_west(TileId t);
int wrap_tile_x(int x, int z);
bool is_valid(TileId t);

// Shortest east-west Mercator difference (a - b), wrapping across the antimeridian.
double wrapped_dx(double a, double b);

// Local Y-up frame centred on a reference point: x = east, y = metres above sea level, z = south.
// Horizontal units are ground metres near the reference (Mercator metres scaled by cos(lat_ref)).
// Rebasing the reference as the vehicle travels keeps the scale error negligible.
struct WorldFrame {
    Mercator ref;
    double k = 1.0;  // ground metres per Mercator metre at the reference latitude

    static WorldFrame centred_on(LatLon p);

    double world_x(double merc_x) const { return wrapped_dx(merc_x, ref.x) * k; }
    double world_z(double merc_y) const { return -(merc_y - ref.y) * k; }
    Mercator to_mercator(double wx, double wz) const;
    LatLon to_latlon(double wx, double wz) const;
};

}  // namespace geo
