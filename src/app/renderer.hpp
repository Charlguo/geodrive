#pragma once
// Draws the sky, the streamed terrain and the vehicle.
//
// Everything is rendered relative to the camera: positions are differenced in double precision on the
// CPU and only the small camera-relative result goes to the GPU as float. That avoids the jitter you
// get from storing planet-sized coordinates in 32-bit floats. A logarithmic depth buffer covers
// 0.3 m to 400 km without z-fighting.

#include <string>

#include "app/camera.hpp"
#include "app/gl_util.hpp"
#include "app/tile_manager.hpp"
#include "core/vehicle.hpp"

namespace app {

struct RenderSettings {
    bool wireframe = false;
    double fov_y_rad = 1.05;
};

class Renderer {
public:
    Renderer() = default;
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool init(const sim::VehicleParams& vehicle, std::string& error);
    void render(int width, int height, const CameraPose& camera, const TileManager& tiles,
                const sim::Vehicle* vehicle, const RenderSettings& settings);

private:
    void draw_terrain(const glm::mat4& view_proj, const CameraPose& camera, const TileManager& tiles, bool wireframe);
    void draw_vehicle(const CameraPose& camera, const sim::Vehicle& vehicle);

    gfx::Program terrain_;
    gfx::Program object_;
    gfx::Program sky_;
    gfx::Mesh body_;
    gfx::Mesh wheel_;
    GLuint sky_vao_ = 0;
    glm::mat4 view_proj_{1.0f};
};

}  // namespace app
