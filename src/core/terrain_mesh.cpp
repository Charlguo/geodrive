#include "core/terrain_mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace terrain {

TerrainMeshData build_terrain_mesh(const Heightfield& hf, double ground_scale, float skirt_depth) {
    const int n = hf.n();
    const double cell = hf.cell();
    const double cell_m = cell * ground_scale;
    const float inv = 1.0f / static_cast<float>(n - 1);

    TerrainMeshData mesh;
    mesh.vertices.reserve(static_cast<std::size_t>(n) * n + 4u * n);
    mesh.indices.reserve(static_cast<std::size_t>(n - 1) * (n - 1) * 6 + 4u * (n - 1) * 6);

    // Grid vertices with central-difference normals.
    for (int j = 0; j < n; ++j) {
        for (int i = 0; i < n; ++i) {
            const int il = std::max(i - 1, 0);
            const int ir = std::min(i + 1, n - 1);
            const int jn = std::max(j - 1, 0);
            const int js = std::min(j + 1, n - 1);
            const double dhdx = (hf.at(ir, j) - hf.at(il, j)) / ((ir - il) * cell_m);
            const double dhdz = (hf.at(i, js) - hf.at(i, jn)) / ((js - jn) * cell_m);
            const double len = std::sqrt(dhdx * dhdx + 1.0 + dhdz * dhdz);

            TerrainVertex v{};
            v.px = static_cast<float>(i * cell);
            v.py = hf.at(i, j);
            v.pz = static_cast<float>(j * cell);
            v.nx = static_cast<float>(-dhdx / len);
            v.ny = static_cast<float>(1.0 / len);
            v.nz = static_cast<float>(-dhdz / len);
            v.u = static_cast<float>(i) * inv;
            v.v = static_cast<float>(j) * inv;
            mesh.vertices.push_back(v);
        }
    }

    const auto idx = [n](int i, int j) { return static_cast<std::uint32_t>(j * n + i); };
    for (int j = 0; j < n - 1; ++j) {
        for (int i = 0; i < n - 1; ++i) {
            const std::uint32_t a = idx(i, j);          // NW
            const std::uint32_t b = idx(i + 1, j);      // NE
            const std::uint32_t c = idx(i, j + 1);      // SW
            const std::uint32_t d = idx(i + 1, j + 1);  // SE
            mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});  // counter-clockwise seen from above
        }
    }

    // Skirts along the four edges.
    const std::array<std::array<int, 4>, 4> edges = {{
        // start i, start j, step i, step j
        {0, 0, 1, 0},      // north
        {0, n - 1, 1, 0},  // south
        {0, 0, 0, 1},      // west
        {n - 1, 0, 0, 1},  // east
    }};
    for (const auto& e : edges) {
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        for (int k = 0; k < n; ++k) {
            TerrainVertex v = mesh.vertices[idx(e[0] + e[2] * k, e[1] + e[3] * k)];
            v.py -= skirt_depth;
            mesh.vertices.push_back(v);
        }
        for (int k = 0; k < n - 1; ++k) {
            const std::uint32_t t0 = idx(e[0] + e[2] * k, e[1] + e[3] * k);
            const std::uint32_t t1 = idx(e[0] + e[2] * (k + 1), e[1] + e[3] * (k + 1));
            const std::uint32_t s0 = base + static_cast<std::uint32_t>(k);
            const std::uint32_t s1 = s0 + 1;
            mesh.indices.insert(mesh.indices.end(), {t0, s0, t1, t1, s0, s1});
        }
    }
    return mesh;
}

}  // namespace terrain
