#include "app/tile_manager.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>

namespace app {

namespace {

double now_seconds() {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double>(clock::now().time_since_epoch()).count();
}

constexpr double kRetryDelaySeconds = 20.0;

}  // namespace

TileManager::TileManager(platform::TileCache& cache, std::vector<LayerSpec> layers, int worker_threads)
    : cache_(cache), layers_(std::move(layers)), centres_(layers_.size()) {
    for (int i = 0; i < std::max(worker_threads, 1); ++i) workers_.emplace_back([this] { worker_loop(); });
}

TileManager::~TileManager() {
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
        queue_.clear();
    }
    wake_.notify_all();
    for (auto& w : workers_) w.join();
    for (auto& [key, tile] : tiles_) destroy(tile);
}

void TileManager::worker_loop() {
    for (;;) {
        Request request;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
            if (stopping_) return;
            const auto best = std::min_element(queue_.begin(), queue_.end(),
                                               [](const Request& a, const Request& b) { return a.priority < b.priority; });
            request = *best;
            queue_.erase(best);
            in_flight_.insert(request.key);
        }
        LoadedTile tile = load_tile(cache_, request.key, layers_[static_cast<std::size_t>(request.key.layer)]);
        {
            std::lock_guard lock(mutex_);
            in_flight_.erase(request.key);
            finished_.push_back(std::move(tile));
        }
    }
}

void TileManager::update(double focus_x, double focus_z, int max_uploads_per_frame) {
    const double now = now_seconds();
    const geo::Mercator focus = frame_.to_mercator(focus_x, focus_z);

    // 1. Which tiles do we want, and how urgently? Closest first; the detailed layer slightly ahead.
    std::unordered_map<TileKey, double, TileKeyHash> wanted;
    std::unordered_set<TileKey, TileKeyHash> keep;  // wanted plus a one-tile margin, to avoid thrashing
    for (std::size_t l = 0; l < layers_.size(); ++l) {
        const LayerSpec& spec = layers_[l];
        const geo::TileCoord tc = geo::to_tile_coord(focus, spec.zoom);
        const int cx = static_cast<int>(std::floor(tc.x));
        const int cy = static_cast<int>(std::floor(tc.y));
        const int n = geo::tiles_per_side(spec.zoom);
        centres_[l] = {spec.zoom, geo::wrap_tile_x(cx, spec.zoom), cy};
        const int margin = spec.radius + 1;
        for (int dy = -margin; dy <= margin; ++dy) {
            for (int dx = -margin; dx <= margin; ++dx) {
                const int y = cy + dy;
                if (y < 0 || y >= n) continue;
                const TileKey key{static_cast<int>(l), {spec.zoom, geo::wrap_tile_x(cx + dx, spec.zoom), y}};
                keep.insert(key);
                if (std::abs(dx) > spec.radius || std::abs(dy) > spec.radius) continue;
                const double ddx = cx + dx + 0.5 - tc.x;
                const double ddy = cy + dy + 0.5 - tc.y;
                wanted[key] = ddx * ddx + ddy * ddy + 2.0 * static_cast<double>(l);
            }
        }
    }

    // 2. Collect finished work from the workers.
    std::vector<LoadedTile> finished;
    {
        std::lock_guard lock(mutex_);
        finished.swap(finished_);
    }
    for (LoadedTile& t : finished) {
        if (!t.ok) {
            retry_after_[t.key] = now + kRetryDelaySeconds;
            last_error_ = t.error;
            std::fprintf(stderr, "[tiles] %s\n", t.error.c_str());
            continue;
        }
        retry_after_.erase(t.key);
        if (keep.count(t.key)) ready_.push_back(std::move(t));
    }

    // 3. Upload the most urgent finished tiles (a few per frame so the frame rate stays smooth).
    std::erase_if(ready_, [&](const LoadedTile& t) { return !keep.count(t.key); });
    std::sort(ready_.begin(), ready_.end(), [&](const LoadedTile& a, const LoadedTile& b) {
        const auto pa = wanted.find(a.key);
        const auto pb = wanted.find(b.key);
        return (pa != wanted.end() ? pa->second : 1e9) < (pb != wanted.end() ? pb->second : 1e9);
    });
    const int uploads = std::min(max_uploads_per_frame, static_cast<int>(ready_.size()));
    for (int i = 0; i < uploads; ++i) upload(std::move(ready_[static_cast<std::size_t>(i)]));
    ready_.erase(ready_.begin(), ready_.begin() + uploads);

    // 4. Evict tiles that fell out of range, and forget old failures there.
    std::erase_if(retry_after_, [&](const auto& entry) { return !keep.count(entry.first); });
    for (auto it = tiles_.begin(); it != tiles_.end();) {
        if (!keep.count(it->first)) {
            destroy(it->second);
            it = tiles_.erase(it);
        } else {
            ++it;
        }
    }

    // 5. Queue whatever is still missing.
    {
        std::lock_guard lock(mutex_);
        queue_.clear();
        for (const auto& [key, priority] : wanted) {
            if (tiles_.count(key) || in_flight_.count(key)) continue;
            if (std::any_of(ready_.begin(), ready_.end(), [&](const LoadedTile& t) { return t.key == key; })) continue;
            const auto retry = retry_after_.find(key);
            if (retry != retry_after_.end() && retry->second > now) continue;
            queue_.push_back({key, priority});
        }
    }
    wake_.notify_all();
}

void TileManager::upload(LoadedTile&& t) {
    GpuTile g;
    g.key = t.key;
    g.north_west = geo::tile_north_west(t.key.id);
    g.size_m = geo::tile_size_m(t.key.id.z);
    g.imagery_fallback = t.imagery_fallback;

    glGenVertexArrays(1, &g.mesh.vao);
    glGenBuffers(1, &g.mesh.vbo);
    glGenBuffers(1, &g.mesh.ibo);
    glBindVertexArray(g.mesh.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g.mesh.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(t.mesh.vertices.size() * sizeof(terrain::TerrainVertex)),
                 t.mesh.vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.mesh.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(t.mesh.indices.size() * sizeof(std::uint32_t)),
                 t.mesh.indices.data(), GL_STATIC_DRAW);
    constexpr GLsizei stride = sizeof(terrain::TerrainVertex);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(terrain::TerrainVertex, px)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(terrain::TerrainVertex, nx)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(terrain::TerrainVertex, u)));
    glBindVertexArray(0);
    g.mesh.index_count = static_cast<GLsizei>(t.mesh.indices.size());

    glGenTextures(1, &g.texture);
    glBindTexture(GL_TEXTURE_2D, g.texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, t.image_size, t.image_size, 0, GL_RGB, GL_UNSIGNED_BYTE, t.image.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (GLAD_GL_ARB_texture_filter_anisotropic || GLAD_GL_EXT_texture_filter_anisotropic) {
        glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, 8.0f);
    }
    glBindTexture(GL_TEXTURE_2D, 0);

    g.heightfield = std::move(t.heightfield);
    auto [it, inserted] = tiles_.try_emplace(g.key, std::move(g));
    if (!inserted) {
        destroy(it->second);
        it->second = std::move(g);
    }
}

void TileManager::destroy(GpuTile& tile) {
    tile.mesh.destroy();
    if (tile.texture) glDeleteTextures(1, &tile.texture);
    tile.texture = 0;
}

const GpuTile* TileManager::find(int layer, double x, double z, geo::Mercator& merc) const {
    merc = frame_.to_mercator(x, z);
    const TileKey key{layer, geo::tile_containing(merc, layers_[static_cast<std::size_t>(layer)].zoom)};
    const auto it = tiles_.find(key);
    return it == tiles_.end() ? nullptr : &it->second;
}

std::optional<terrain::HeightSample> TileManager::ground_at(double x, double z) const {
    geo::Mercator merc;
    const GpuTile* t = find(0, x, z, merc);
    if (!t) return std::nullopt;
    const double lx = geo::wrapped_dx(merc.x, t->north_west.x);
    const double lz = t->north_west.y - merc.y;
    return t->heightfield.sample(lx, lz, frame_.k);
}

std::optional<double> TileManager::height_any(double x, double z) const {
    for (int l = 0; l < static_cast<int>(layers_.size()); ++l) {
        geo::Mercator merc;
        if (const GpuTile* t = find(l, x, z, merc)) {
            return t->heightfield.sample(geo::wrapped_dx(merc.x, t->north_west.x), t->north_west.y - merc.y, frame_.k).height;
        }
    }
    return std::nullopt;
}

TileStats TileManager::stats() const {
    TileStats s;
    s.loaded = static_cast<int>(tiles_.size());
    s.failed = static_cast<int>(retry_after_.size());
    s.last_error = last_error_;
    std::lock_guard lock(mutex_);
    s.queued = static_cast<int>(queue_.size() + ready_.size());
    s.downloading = static_cast<int>(in_flight_.size());
    return s;
}

}  // namespace app
