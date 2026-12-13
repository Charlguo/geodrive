#pragma once
// Main-thread side of terrain streaming. Decides which tiles are needed around the focus point,
// hands downloads to a pool of worker threads, uploads finished tiles to the GPU, evicts old ones,
// and answers ground-height queries for the physics.

#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "app/gl_util.hpp"
#include "app/tile_loader.hpp"
#include "core/geo.hpp"
#include "core/vehicle.hpp"

namespace app {

struct GpuTile {
    TileKey key;
    gfx::Mesh mesh;
    GLuint texture = 0;
    terrain::Heightfield heightfield;
    geo::Mercator north_west;
    double size_m = 0.0;  // Mercator metres
    bool imagery_fallback = false;
};

struct TileStats {
    int loaded = 0;
    int queued = 0;
    int downloading = 0;
    int failed = 0;
    std::string last_error;
};

class TileManager : public sim::GroundQuery {
public:
    TileManager(platform::TileCache& cache, std::vector<LayerSpec> layers, int worker_threads);
    ~TileManager() override;
    TileManager(const TileManager&) = delete;
    TileManager& operator=(const TileManager&) = delete;

    void set_frame(const geo::WorldFrame& frame) { frame_ = frame; }
    const geo::WorldFrame& frame() const { return frame_; }

    // Call once per frame on the GL thread. focus = world position to stream terrain around.
    void update(double focus_x, double focus_z, int max_uploads_per_frame);

    // Ground under a world position, from the most detailed layer only (what the physics drives on).
    std::optional<terrain::HeightSample> ground_at(double x, double z) const override;
    // Height from whichever layer is loaded (used to keep the camera above ground).
    std::optional<double> height_any(double x, double z) const;

    const std::vector<LayerSpec>& layers() const { return layers_; }
    geo::TileId layer_centre(int layer) const { return centres_[static_cast<std::size_t>(layer)]; }
    bool is_loaded(const TileKey& key) const { return tiles_.count(key) != 0; }
    const std::unordered_map<TileKey, GpuTile, TileKeyHash>& tiles() const { return tiles_; }
    TileStats stats() const;

private:
    struct Request {
        TileKey key;
        double priority = 0.0;
    };

    void worker_loop();
    void upload(LoadedTile&& tile);
    static void destroy(GpuTile& tile);
    const GpuTile* find(int layer, double x, double z, geo::Mercator& merc_out) const;

    platform::TileCache& cache_;
    std::vector<LayerSpec> layers_;
    geo::WorldFrame frame_;
    std::vector<geo::TileId> centres_;

    // Main thread only.
    std::unordered_map<TileKey, GpuTile, TileKeyHash> tiles_;
    std::unordered_map<TileKey, double, TileKeyHash> retry_after_;
    std::vector<LoadedTile> ready_;
    std::string last_error_;

    // Shared with workers (guarded by mutex_).
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    bool stopping_ = false;
    std::vector<Request> queue_;
    std::unordered_set<TileKey, TileKeyHash> in_flight_;
    std::vector<LoadedTile> finished_;

    std::vector<std::thread> workers_;
};

}  // namespace app
