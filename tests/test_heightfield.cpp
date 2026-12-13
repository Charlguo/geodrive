#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "core/heightfield.hpp"

using terrain::decode_terrarium;
using terrain::Heightfield;

TEST(Terrarium, DecodesSeaLevelAndKnownHeights) {
    EXPECT_FLOAT_EQ(decode_terrarium(128, 0, 0), 0.0f);
    EXPECT_FLOAT_EQ(decode_terrarium(128, 10, 128), 10.5f);
    EXPECT_FLOAT_EQ(decode_terrarium(162, 144, 0), 8848.0f);  // Everest
    EXPECT_FLOAT_EQ(decode_terrarium(127, 255, 0), -1.0f);
}

TEST(Heightfield, FromPixelCentresBuildsCornerGrid) {
    // A plane rising 1 m per pixel eastward, sampled at pixel centres.
    const int size = 8;
    std::vector<float> pixels(size * size);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) pixels[y * size + x] = static_cast<float>(x) + 0.5f;

    const Heightfield hf = Heightfield::from_pixel_centres(pixels, size, 1, 80.0);
    ASSERT_EQ(hf.n(), 9);
    EXPECT_DOUBLE_EQ(hf.cell(), 10.0);
    // Interior corners land exactly on the plane; border corners clamp to the edge pixel centre.
    EXPECT_FLOAT_EQ(hf.at(4, 4), 4.0f);
    EXPECT_FLOAT_EQ(hf.at(0, 0), 0.5f);
    EXPECT_FLOAT_EQ(hf.at(8, 3), 7.5f);
}

TEST(Heightfield, StrideReducesResolution) {
    std::vector<float> pixels(256 * 256, 100.0f);
    const Heightfield hf = Heightfield::from_pixel_centres(pixels, 256, 4, 1000.0);
    EXPECT_EQ(hf.n(), 65);
    EXPECT_FLOAT_EQ(hf.min_height(), 100.0f);
    EXPECT_FLOAT_EQ(hf.max_height(), 100.0f);
}

TEST(Heightfield, SampleMatchesCornersAndTriangles) {
    // One cell: NW=0, NE=10, SW=20, SE=40. Split along the NE-SW diagonal.
    const Heightfield hf(2, 1.0, {0.0f, 10.0f, 20.0f, 40.0f});
    EXPECT_DOUBLE_EQ(hf.sample(0, 0, 1).height, 0.0);
    EXPECT_DOUBLE_EQ(hf.sample(1, 0, 1).height, 10.0);
    EXPECT_DOUBLE_EQ(hf.sample(0, 1, 1).height, 20.0);
    EXPECT_DOUBLE_EQ(hf.sample(1, 1, 1).height, 40.0);
    // On the diagonal both triangles agree.
    EXPECT_DOUBLE_EQ(hf.sample(0.5, 0.5, 1).height, 15.0);
    // NW triangle is the plane h = 10x + 20z.
    EXPECT_DOUBLE_EQ(hf.sample(0.25, 0.25, 1).height, 7.5);
    // SE triangle is the plane through NE, SW, SE.
    EXPECT_DOUBLE_EQ(hf.sample(0.75, 0.75, 1).height, 40 - 20 * 0.25 - 30 * 0.25);
}

TEST(Heightfield, NormalPointsUpAndAwayFromSlope) {
    // Rises 1 m per metre eastward: normal = (-1, 1, 0) / sqrt(2).
    const Heightfield hf(2, 10.0, {0.0f, 10.0f, 0.0f, 10.0f});
    const auto s = hf.sample(3.0, 7.0, 1.0);
    EXPECT_NEAR(s.normal.x, -std::sqrt(0.5), 1e-12);
    EXPECT_NEAR(s.normal.y, std::sqrt(0.5), 1e-12);
    EXPECT_NEAR(s.normal.z, 0.0, 1e-12);
    // Halving the ground scale doubles the slope.
    const auto steep = hf.sample(3.0, 7.0, 0.5);
    EXPECT_NEAR(steep.normal.x / steep.normal.y, -2.0, 1e-12);
}

TEST(Heightfield, SampleClampsOutsideTheGrid) {
    const Heightfield hf(2, 1.0, {1.0f, 2.0f, 3.0f, 4.0f});
    EXPECT_DOUBLE_EQ(hf.sample(-5, -5, 1).height, 1.0);
    EXPECT_DOUBLE_EQ(hf.sample(5, 5, 1).height, 4.0);
}
