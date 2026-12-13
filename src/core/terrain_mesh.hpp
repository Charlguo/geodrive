#pragma once
// Converts a heightfield into a renderable triangle mesh.

#include <cstdint>
#include <vector>

#include "core/heightfield.hpp"

namespace terrain {

struct TerrainVertex {
    float px, py, pz;  // tile-local: x east, z south (Mercator metres), y = metres above sea level
    float nx, ny, nz;  // unit normal in ground metres
    float u, v;        // imagery texture coordinates
};

struct TerrainMeshData {
    std::vector<TerrainVertex> vertices;
    std::vector<std::uint32_t> indices;
};

// Grid mesh with the same triangle split as Heightfield::sample, plus "skirts": strips hanging
// `skirt_depth` metres down from every edge that hide cracks where neighbouring tiles disagree.
TerrainMeshData build_terrain_mesh(const Heightfield& hf, double ground_scale, float skirt_depth);

}  // namespace terrain
