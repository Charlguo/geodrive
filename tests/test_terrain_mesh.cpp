#include <gtest/gtest.h>

#include <random>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include "core/terrain_mesh.hpp"

using terrain::build_terrain_mesh;
using terrain::Heightfield;

namespace {
Heightfield bumpy(int n, double size) {
    std::vector<float> h(static_cast<std::size_t>(n) * n);
    std::mt19937 rng(42);
    std::uniform_real_distribution<float> dist(0.0f, 50.0f);
    for (auto& v : h) v = dist(rng);
    return Heightfield(n, size, std::move(h));
}

glm::dvec3 pos(const terrain::TerrainVertex& v) { return {v.px, v.py, v.pz}; }
}  // namespace

TEST(TerrainMesh, CountsIncludeSkirts) {
    const auto mesh = build_terrain_mesh(bumpy(5, 100.0), 1.0, 20.0f);
    EXPECT_EQ(mesh.vertices.size(), 5u * 5u + 4u * 5u);
    EXPECT_EQ(mesh.indices.size(), 4u * 4u * 6u + 4u * 4u * 6u);
    for (auto i : mesh.indices) EXPECT_LT(i, mesh.vertices.size());
}

TEST(TerrainMesh, FlatGridFacesUp) {
    const Heightfield flat(3, 10.0, std::vector<float>(9, 5.0f));
    const auto mesh = build_terrain_mesh(flat, 1.0, 10.0f);
    for (int k = 0; k < 9; ++k) {
        EXPECT_FLOAT_EQ(mesh.vertices[k].ny, 1.0f);
        EXPECT_FLOAT_EQ(mesh.vertices[k].py, 5.0f);
    }
    // Every surface triangle winds counter-clockwise seen from above (geometric normal +y).
    const std::size_t surface_indices = 2u * 2u * 6u;
    for (std::size_t t = 0; t < surface_indices; t += 3) {
        const glm::dvec3 a = pos(mesh.vertices[mesh.indices[t]]);
        const glm::dvec3 b = pos(mesh.vertices[mesh.indices[t + 1]]);
        const glm::dvec3 c = pos(mesh.vertices[mesh.indices[t + 2]]);
        EXPECT_GT(glm::cross(b - a, c - a).y, 0.0);
    }
}

TEST(TerrainMesh, TrianglesMatchHeightfieldSampling) {
    // Physics (Heightfield::sample) and graphics (the mesh) must describe the same surface.
    const Heightfield hf = bumpy(9, 80.0);
    const auto mesh = build_terrain_mesh(hf, 1.0, 10.0f);
    const std::size_t surface_indices = 8u * 8u * 6u;
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> unit(0.05, 0.9);
    for (std::size_t t = 0; t < surface_indices; t += 3) {
        const glm::dvec3 a = pos(mesh.vertices[mesh.indices[t]]);
        const glm::dvec3 b = pos(mesh.vertices[mesh.indices[t + 1]]);
        const glm::dvec3 c = pos(mesh.vertices[mesh.indices[t + 2]]);
        double u = unit(rng);
        double v = unit(rng) * (1.0 - u);
        const glm::dvec3 p = a + (b - a) * u + (c - a) * v;
        EXPECT_NEAR(hf.sample(p.x, p.z, 1.0).height, p.y, 1e-3);
    }
}

TEST(TerrainMesh, SkirtsHangBelowEdges) {
    const Heightfield hf = bumpy(4, 30.0);
    const auto mesh = build_terrain_mesh(hf, 1.0, 25.0f);
    const std::size_t grid = 16;
    for (std::size_t k = grid; k < mesh.vertices.size(); ++k) {
        const auto& v = mesh.vertices[k];
        EXPECT_NEAR(v.py, hf.sample(v.px, v.pz, 1.0).height - 25.0, 1e-3);
    }
}
