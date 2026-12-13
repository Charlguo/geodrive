#pragma once
// A square grid of terrain heights and exact height/normal queries on it.

#include <cstdint>
#include <utility>
#include <vector>

#include <glm/vec3.hpp>

namespace terrain {

// Decode one pixel of an AWS / Mapzen "terrarium" elevation tile into metres above sea level.
constexpr float decode_terrarium(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    return (static_cast<float>(r) * 256.0f + static_cast<float>(g) + static_cast<float>(b) / 256.0f) - 32768.0f;
}

struct HeightSample {
    double height = 0.0;
    glm::dvec3 normal{0.0, 1.0, 0.0};
};

// n x n heights at grid corners, row-major, row 0 on the north edge, column 0 on the west edge.
// Local coordinates: x east and z south from the north-west corner, in the same unit as `size`.
//
// Each grid cell is split into two triangles along the north-east / south-west diagonal,
// exactly like the render mesh, so the physics surface matches what you see.
class Heightfield {
public:
    Heightfield() = default;
    Heightfield(int n, double size, std::vector<float> heights);

    // Build corner heights from a square image of heights sampled at pixel centres
    // (e.g. a 256x256 terrarium tile). `stride` keeps every stride-th corner (1 = full detail).
    static Heightfield from_pixel_centres(const std::vector<float>& pixels, int pixel_size, int stride,
                                          double size);

    int n() const { return n_; }
    double size() const { return size_; }
    double cell() const { return size_ / (n_ - 1); }
    float at(int i, int j) const { return heights_[static_cast<std::size_t>(j) * n_ + i]; }
    float min_height() const { return min_; }
    float max_height() const { return max_; }
    bool empty() const { return heights_.empty(); }

    // Height and surface normal at local (x, z). `ground_scale` converts local horizontal units
    // to metres so the normal is correct (heights are always metres). Clamped to the grid.
    HeightSample sample(double x, double z, double ground_scale) const;

private:
    int n_ = 0;
    double size_ = 0.0;
    std::vector<float> heights_;
    float min_ = 0.0f;
    float max_ = 0.0f;
};

}  // namespace terrain
