#include <gtest/gtest.h>

#include "core/geo.hpp"

using namespace geo;

TEST(Geo, MercatorRoundTrip) {
    for (const LatLon p : {LatLon{0, 0}, LatLon{37.7456, -119.5936}, LatLon{-50.94, -73.41}, LatLon{64.1, 179.9}}) {
        const LatLon back = to_latlon(to_mercator(p));
        EXPECT_NEAR(back.lat_deg, p.lat_deg, 1e-9);
        EXPECT_NEAR(back.lon_deg, p.lon_deg, 1e-9);
    }
}

TEST(Geo, MercatorExtentsMatchWebMercator) {
    EXPECT_NEAR(to_mercator({0, 180}).x, 20037508.342789244, 1e-6);
    EXPECT_NEAR(to_mercator({kMaxLatitudeDeg, 0}).y, 20037508.342789244, 1e-3);
}

TEST(Geo, TileContainingKnownPlace) {
    // Yosemite Valley at zoom 12 is tile 12/687/1583 (checked against the live tile server).
    const TileId t = tile_containing(to_mercator({37.7456, -119.5936}), 12);
    EXPECT_EQ(t, (TileId{12, 687, 1583}));
}

TEST(Geo, TileNorthWestCornerIsInsideTile) {
    const TileId t{10, 300, 400};
    const Mercator nw = tile_north_west(t);
    const double half = tile_size_m(t.z) / 2;
    EXPECT_EQ(tile_containing({nw.x + half, nw.y - half}, t.z), t);
}

TEST(Geo, TileXWrapsAroundTheWorld) {
    EXPECT_EQ(wrap_tile_x(-1, 3), 7);
    EXPECT_EQ(wrap_tile_x(8, 3), 0);
    EXPECT_EQ(tile_containing(to_mercator({0, 180.0 - 1e-9}), 3).x, 7);
}

TEST(Geo, GroundScaleIsCosLatitude) {
    EXPECT_NEAR(ground_scale(0), 1.0, 1e-12);
    EXPECT_NEAR(ground_scale(60), 0.5, 1e-12);
}

TEST(Geo, WorldFrameRoundTripAndAxes) {
    const WorldFrame f = WorldFrame::centred_on({46.0, 7.7});
    const LatLon back = f.to_latlon(1500.0, -2500.0);
    const Mercator m = f.to_mercator(1500.0, -2500.0);
    EXPECT_NEAR(f.world_x(m.x), 1500.0, 1e-6);
    EXPECT_NEAR(f.world_z(m.y), -2500.0, 1e-6);
    EXPECT_GT(back.lon_deg, 7.7);   // +x is east
    EXPECT_GT(back.lat_deg, 46.0);  // -z is north
}

TEST(Geo, WorldFrameDistancesAreGroundMetres) {
    // One degree of latitude is ~111 km; the local frame should agree to within 0.5%.
    const WorldFrame f = WorldFrame::centred_on({45.0, 10.0});
    const Mercator north = to_mercator({45.5, 10.0});
    const Mercator south = to_mercator({44.5, 10.0});
    const double metres = f.world_z(south.y) - f.world_z(north.y);
    EXPECT_NEAR(metres, 111132.0, 111132.0 * 0.005);
}

TEST(Geo, WorldFrameAcrossAntimeridian) {
    const WorldFrame f = WorldFrame::centred_on({0.0, 179.99});
    const Mercator east = to_mercator({0.0, -179.99});
    EXPECT_GT(f.world_x(east.x), 0.0);
    EXPECT_LT(f.world_x(east.x), 3000.0);
}
