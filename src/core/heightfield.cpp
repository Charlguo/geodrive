#include "core/heightfield.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>

#include <glm/geometric.hpp>

namespace terrain {

Heightfield::Heightfield(int n, double size, std::vector<float> heights)
    : n_(n), size_(size), heights_(std::move(heights)) {
    assert(n_ >= 2);
    assert(heights_.size() == static_cast<std::size_t>(n_) * n_);
    const auto [lo, hi] = std::minmax_element(heights_.begin(), heights_.end());
    min_ = *lo;
    max_ = *hi;
}

Heightfield Heightfield::from_pixel_centres(const std::vector<float>& pixels, int pixel_size, int stride,
                                            double size) {
    assert(pixel_size % stride == 0);
    assert(pixels.size() == static_cast<std::size_t>(pixel_size) * pixel_size);

    const auto pixel = [&](int px, int py) {
        px = std::clamp(px, 0, pixel_size - 1);
        py = std::clamp(py, 0, pixel_size - 1);
        return pixels[static_cast<std::size_t>(py) * pixel_size + px];
    };

    // Corner (i, j) sits on the pixel-grid corner (i*stride, j*stride). Pixel centres are at +0.5,
    // so bilinearly interpolate the surrounding pixel centres (clamped at the tile border).
    const int n = pixel_size / stride + 1;
    std::vector<float> heights(static_cast<std::size_t>(n) * n);
    for (int j = 0; j < n; ++j) {
        for (int i = 0; i < n; ++i) {
            const double u = std::clamp(i * stride - 0.5, 0.0, pixel_size - 1.0);
            const double v = std::clamp(j * stride - 0.5, 0.0, pixel_size - 1.0);
            const int x0 = static_cast<int>(std::floor(u));
            const int y0 = static_cast<int>(std::floor(v));
            const double fx = u - x0;
            const double fy = v - y0;
            const double top = pixel(x0, y0) * (1.0 - fx) + pixel(x0 + 1, y0) * fx;
            const double bottom = pixel(x0, y0 + 1) * (1.0 - fx) + pixel(x0 + 1, y0 + 1) * fx;
            heights[static_cast<std::size_t>(j) * n + i] = static_cast<float>(top * (1.0 - fy) + bottom * fy);
        }
    }
    return Heightfield(n, size, std::move(heights));
}

HeightSample Heightfield::sample(double x, double z, double ground_scale) const {
    const double c = cell();
    const double gx = std::clamp(x / c, 0.0, static_cast<double>(n_ - 1));
    const double gz = std::clamp(z / c, 0.0, static_cast<double>(n_ - 1));
    const int i = std::min(static_cast<int>(gx), n_ - 2);
    const int j = std::min(static_cast<int>(gz), n_ - 2);
    const double fx = gx - i;
    const double fz = gz - j;

    // Cell corners: a = NW, b = NE, c = SW, d = SE. Triangles (a, c, b) and (b, c, d).
    const double a = at(i, j);
    const double b = at(i + 1, j);
    const double cc = at(i, j + 1);
    const double d = at(i + 1, j + 1);

    HeightSample s;
    double dhdx = 0.0;  // per grid cell
    double dhdz = 0.0;
    if (fx + fz <= 1.0) {
        s.height = a + (b - a) * fx + (cc - a) * fz;
        dhdx = b - a;
        dhdz = cc - a;
    } else {
        s.height = d + (cc - d) * (1.0 - fx) + (b - d) * (1.0 - fz);
        dhdx = d - cc;
        dhdz = d - b;
    }
    const double cell_m = c * ground_scale;
    s.normal = glm::normalize(glm::dvec3(-dhdx / cell_m, 1.0, -dhdz / cell_m));
    return s;
}

}  // namespace terrain
