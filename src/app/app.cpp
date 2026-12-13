#include "app/app.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <glm/geometric.hpp>
#include <stb_image_write.h>

#include "app/camera.hpp"
#include "app/locations.hpp"
#include "app/renderer.hpp"
#include "app/tile_manager.hpp"
#include "app/ui.hpp"
#include "core/vehicle.hpp"
#include "platform/http.hpp"
#include "platform/paths.hpp"
#include "platform/tile_cache.hpp"

namespace app {

namespace {

constexpr double kPhysicsStep = 1.0 / 120.0;
constexpr double kRebaseDistance = 20000.0;  // re-centre the world frame every 20 km
constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
constexpr double kMouseSensitivity = 0.005;

// Detail rings: 30 m terrain with ~15 m imagery near the vehicle, coarser terrain out to ~100 km.
std::vector<LayerSpec> default_layers() {
    return {
        {12, 2, 1, 1, 60.0f},   // ~7.6 km tiles at mid latitudes, full detail, imagery at zoom 13
        {10, 3, 2, 0, 250.0f},  // ~30 km tiles, half detail, imagery at zoom 10
    };
}

// Reads the back buffer and writes it as a PNG.
bool save_screenshot(int width, int height, const std::filesystem::path& path) {
    if (width <= 0 || height <= 0) return false;
    const auto row = static_cast<std::size_t>(width) * 3;
    std::vector<unsigned char> pixels(row * static_cast<std::size_t>(height));
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    for (int y = 0; y < height / 2; ++y) {  // OpenGL rows start at the bottom
        std::swap_ranges(pixels.begin() + static_cast<std::ptrdiff_t>(row * static_cast<std::size_t>(y)),
                         pixels.begin() + static_cast<std::ptrdiff_t>(row * static_cast<std::size_t>(y + 1)),
                         pixels.begin() + static_cast<std::ptrdiff_t>(row * static_cast<std::size_t>(height - 1 - y)));
    }
    return stbi_write_png(path.string().c_str(), width, height, 3, pixels.data(), static_cast<int>(row)) != 0;
}

class Game {
public:
    Game(GLFWwindow* window, const Options& options)
        : window_(window),
          options_(options),
          cache_(options.cache_dir.empty() ? platform::default_cache_dir() : options.cache_dir, http_),
          tiles_(cache_, default_layers(), options.threads) {
        std::fprintf(stdout, "Tile cache: %s\n", cache_.dir().string().c_str());
        teleport(options.start, options.start_heading_deg);
    }

    bool init(std::string& error) { return renderer_.init(vehicle_.params(), error); }

    void on_scroll(double dy) { scroll_ += dy; }

    // A screenshot path to save after this frame is drawn (empty = none), and whether to quit after it.
    std::filesystem::path take_screenshot_request() { return std::exchange(screenshot_request_, {}); }

    void frame(double dt) {
        const ImGuiIO& io = ImGui::GetIO();
        handle_hotkeys(io);
        run_automation(dt);
        const sim::VehicleInput input = io.WantCaptureKeyboard ? sim::VehicleInput{} : vehicle_input();
        handle_mouse(io);

        // Stream terrain around whatever we are looking at.
        const glm::dvec3 focus = (settings_.free_camera && !waiting_) ? free_.pose().position : vehicle_.position();
        tiles_.update(focus.x, focus.z, 3);

        // Drop the vehicle onto the ground once the terrain under it has arrived.
        if (waiting_) {
            if (const auto g = tiles_.ground_at(vehicle_.position().x, vehicle_.position().z)) {
                vehicle_.reset({vehicle_.position().x, g->height + 1.8, vehicle_.position().z}, spawn_heading_);
                chase_.snap_to(spawn_heading_);
                waiting_ = false;
                if (options_.aerial && !settings_.free_camera) {
                    const glm::dvec3 v = vehicle_.position();
                    const glm::dvec3 back(-std::sin(spawn_heading_), 0.0, std::cos(spawn_heading_));
                    const glm::dvec3 eye = v + back * 3500.0 + glm::dvec3(0.0, 1400.0, 0.0);
                    settings_.free_camera = true;
                    free_.place({eye, glm::normalize(v + glm::dvec3(0.0, 300.0, 0.0) - eye), {0.0, 1.0, 0.0}});
                }
            }
        }

        accumulator_ = std::min(accumulator_ + dt, 0.25);
        while (accumulator_ >= kPhysicsStep) {
            if (!waiting_) vehicle_.step(kPhysicsStep, input, tiles_);
            accumulator_ -= kPhysicsStep;
        }
        rebase_if_far();

        const CameraPose pose = camera_pose(dt);
        draw_ui(dt);

        int w = 0;
        int h = 0;
        glfwGetFramebufferSize(window_, &w, &h);
        renderer_.render(w, h, pose, tiles_, waiting_ ? nullptr : &vehicle_, render_settings_);
    }

private:
    void run_automation(double dt) {
        elapsed_ += dt;
        if (options_.screenshot.empty() || auto_shot_taken_) return;
        const TileStats s = tiles_.stats();
        if (!waiting_ && s.queued == 0 && s.downloading == 0) idle_ += dt;
        if (idle_ >= options_.screenshot_delay || elapsed_ > 180.0) {
            screenshot_request_ = options_.screenshot;
            auto_shot_taken_ = true;
            quit_after_shot_ = true;
        }
    }

    void teleport(geo::LatLon where, double heading_deg) {
        frame_ = geo::WorldFrame::centred_on(where);
        tiles_.set_frame(frame_);
        spawn_heading_ = heading_deg * kDegToRad;
        vehicle_.reset({0.0, 0.0, 0.0}, spawn_heading_);
        chase_.snap_to(spawn_heading_);
        waiting_ = true;
        if (settings_.free_camera) free_.place({{0.0, 3000.0, 0.0}, glm::normalize(glm::dvec3(0.0, -0.4, -1.0)), {0, 1, 0}});
        std::fprintf(stdout, "Driving to %.5f, %.5f\n", where.lat_deg, where.lon_deg);
    }

    void rebase_if_far() {
        const glm::dvec3 p = vehicle_.position();
        if (waiting_ || std::hypot(p.x, p.z) < kRebaseDistance) return;
        const geo::WorldFrame next = geo::WorldFrame::centred_on(frame_.to_latlon(p.x, p.z));
        const double scale = next.k / frame_.k;
        const glm::dvec3 offset(-p.x, 0.0, -p.z);
        vehicle_.rebase(offset, scale);
        free_.rebase(offset, scale);
        frame_ = next;
        tiles_.set_frame(frame_);
    }

    bool pressed_once(int key) {
        const bool down = glfwGetKey(window_, key) == GLFW_PRESS;
        const bool fired = down && !key_was_down_[static_cast<std::size_t>(key)];
        key_was_down_[static_cast<std::size_t>(key)] = down;
        return fired;
    }

    bool down(int key) const { return glfwGetKey(window_, key) == GLFW_PRESS; }

    void handle_hotkeys(const ImGuiIO& io) {
        if (io.WantCaptureKeyboard) return;
        if (pressed_once(GLFW_KEY_C)) toggle_free_camera();
        if (pressed_once(GLFW_KEY_R)) flip_upright();
        if (pressed_once(GLFW_KEY_F12)) {
            const auto stamp = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            screenshot_request_ = "geodrive-" + std::to_string(stamp) + ".png";
        }
        for (int i = 0; i < static_cast<int>(kPlaces.size()); ++i) {
            if (pressed_once(GLFW_KEY_1 + i)) teleport(kPlaces[static_cast<std::size_t>(i)].where, kPlaces[static_cast<std::size_t>(i)].heading_deg);
        }
    }

    void toggle_free_camera() {
        settings_.free_camera = !settings_.free_camera;
        if (settings_.free_camera) free_.place(last_pose_);
    }

    void flip_upright() {
        if (waiting_) return;
        const glm::dvec3 p = vehicle_.position();
        const auto g = tiles_.ground_at(p.x, p.z);
        vehicle_.reset({p.x, (g ? g->height : p.y) + 2.0, p.z}, vehicle_.heading());
    }

    sim::VehicleInput vehicle_input() const {
        sim::VehicleInput in;
        const bool wasd = !settings_.free_camera;  // in free-camera mode WASD flies the camera
        const bool forward = down(GLFW_KEY_UP) || (wasd && down(GLFW_KEY_W));
        const bool back = down(GLFW_KEY_DOWN) || (wasd && down(GLFW_KEY_S));
        const bool left = down(GLFW_KEY_LEFT) || (wasd && down(GLFW_KEY_A));
        const bool right = down(GLFW_KEY_RIGHT) || (wasd && down(GLFW_KEY_D));
        if (forward || options_.autodrive) in.throttle = 1.0;
        if (back) {
            if (vehicle_.forward_speed() > 1.0) in.brake = 1.0;
            else in.throttle = -1.0;
        }
        in.steer = (right ? 1.0 : 0.0) - (left ? 1.0 : 0.0);
        in.handbrake = down(GLFW_KEY_SPACE);
        return in;
    }

    void handle_mouse(const ImGuiIO& io) {
        double x = 0.0;
        double y = 0.0;
        glfwGetCursorPos(window_, &x, &y);
        const double dx = x - last_cursor_x_;
        const double dy = y - last_cursor_y_;
        last_cursor_x_ = x;
        last_cursor_y_ = y;
        const bool dragging = !io.WantCaptureMouse && glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
        if (dragging) {
            if (settings_.free_camera) free_.look(dx * kMouseSensitivity, -dy * kMouseSensitivity);
            else chase_.orbit(dx * kMouseSensitivity, dy * kMouseSensitivity);
        }
        if (!io.WantCaptureMouse && scroll_ != 0.0 && !settings_.free_camera) chase_.zoom(scroll_);
        scroll_ = 0.0;
    }

    CameraPose camera_pose(double dt) {
        CameraPose pose;
        if (settings_.free_camera) {
            const ImGuiIO& io = ImGui::GetIO();
            if (!io.WantCaptureKeyboard) {
                const double f = (down(GLFW_KEY_W) ? 1.0 : 0.0) - (down(GLFW_KEY_S) ? 1.0 : 0.0);
                const double r = (down(GLFW_KEY_D) ? 1.0 : 0.0) - (down(GLFW_KEY_A) ? 1.0 : 0.0);
                const double u = (down(GLFW_KEY_E) ? 1.0 : 0.0) - (down(GLFW_KEY_Q) ? 1.0 : 0.0);
                free_.move(dt, f, r, u, down(GLFW_KEY_LEFT_SHIFT) || down(GLFW_KEY_RIGHT_SHIFT));
            }
            const glm::dvec3 p = free_.pose().position;
            if (const auto h = tiles_.height_any(p.x, p.z)) free_.set_min_height(*h + 2.0);
            pose = free_.pose();
        } else {
            glm::dvec3 target = vehicle_.position() + glm::dvec3(0.0, 1.2, 0.0);
            if (waiting_) target.y = tiles_.height_any(target.x, target.z).value_or(1500.0) + 3.0;
            pose = chase_.update(dt, target, vehicle_.heading(), vehicle_.forward_speed());
            if (const auto h = tiles_.height_any(pose.position.x, pose.position.z); h && pose.position.y < *h + 1.5) {
                pose.position.y = *h + 1.5;
                pose.forward = glm::normalize(target - pose.position);
            }
        }
        last_pose_ = pose;
        return pose;
    }

    void draw_ui(double dt) {
        fps_ = fps_ * 0.95 + (dt > 0.0 ? 1.0 / dt : 0.0) * 0.05;
        const glm::dvec3 p = vehicle_.position();
        UiReadout r;
        r.position = frame_.to_latlon(p.x, p.z);
        const auto g = tiles_.ground_at(p.x, p.z);
        r.elevation_m = g ? g->height : 0.0;
        r.speed_kmh = std::abs(vehicle_.forward_speed()) * 3.6;
        r.heading_deg = std::fmod(vehicle_.heading() / kDegToRad + 360.0, 360.0);
        r.waiting_for_terrain = waiting_;
        r.tiles = tiles_.stats();
        r.fps = fps_;

        const bool was_free = settings_.free_camera;
        const UiActions a = ui_.draw(r, settings_);
        if (settings_.free_camera && !was_free) free_.place(last_pose_);
        render_settings_.wireframe = settings_.wireframe;
        if (a.teleport) teleport(*a.teleport, a.teleport_heading_deg);
        if (a.reset_vehicle) flip_upright();
    }

public:
    bool quit_after_shot() const { return quit_after_shot_; }

private:
    GLFWwindow* window_;
    Options options_;
    platform::HttpClient http_;
    platform::TileCache cache_;
    TileManager tiles_;
    Renderer renderer_;
    Ui ui_;

    geo::WorldFrame frame_;
    sim::Vehicle vehicle_;
    ChaseCamera chase_;
    FreeCamera free_;
    CameraPose last_pose_;
    UiSettings settings_;
    RenderSettings render_settings_;

    bool waiting_ = true;
    double spawn_heading_ = 0.0;
    double accumulator_ = 0.0;
    double scroll_ = 0.0;
    double last_cursor_x_ = 0.0;
    double last_cursor_y_ = 0.0;
    double fps_ = 60.0;
    std::array<bool, GLFW_KEY_LAST + 1> key_was_down_{};

    double elapsed_ = 0.0;
    double idle_ = 0.0;
    bool auto_shot_taken_ = false;
    bool quit_after_shot_ = false;
    std::filesystem::path screenshot_request_;
};

void on_glfw_error(int code, const char* message) { std::fprintf(stderr, "GLFW error %d: %s\n", code, message); }

void on_scroll(GLFWwindow* window, double, double dy) {
    if (auto* game = static_cast<Game*>(glfwGetWindowUserPointer(window))) game->on_scroll(dy);
}

}  // namespace

int run(const Options& options) {
    glfwSetErrorCallback(on_glfw_error);
    if (!glfwInit()) return 1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_SAMPLES, 4);
    GLFWwindow* window = glfwCreateWindow(1600, 900, "geodrive", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    if (!gladLoadGL(glfwGetProcAddress)) {
        std::fprintf(stderr, "Could not load OpenGL 3.3\n");
        glfwTerminate();
        return 1;
    }
    std::fprintf(stdout, "OpenGL %s on %s\n", reinterpret_cast<const char*>(glGetString(GL_VERSION)),
                 reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    glEnable(GL_MULTISAMPLE);

    // Our scroll callback must be installed before ImGui so ImGui chains to it.
    glfwSetScrollCallback(window, on_scroll);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::StyleColorsDark();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    int code = 0;
    {
        auto game = std::make_unique<Game>(window, options);
        glfwSetWindowUserPointer(window, game.get());
        std::string error;
        if (!game->init(error)) {
            std::fprintf(stderr, "Renderer setup failed: %s\n", error.c_str());
            code = 1;
        } else {
            double last = glfwGetTime();
            const double start = last;
            long long frames = 0;
            while (!glfwWindowShouldClose(window)) {
                ++frames;
                glfwPollEvents();
                const double now = glfwGetTime();
                const double dt = std::clamp(now - last, 0.0, 0.1);
                last = now;

                ImGui_ImplOpenGL3_NewFrame();
                ImGui_ImplGlfw_NewFrame();
                ImGui::NewFrame();
                game->frame(dt);
                ImGui::Render();
                ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
                if (const std::filesystem::path shot = game->take_screenshot_request(); !shot.empty()) {
                    int w = 0;
                    int h = 0;
                    glfwGetFramebufferSize(window, &w, &h);
                    if (save_screenshot(w, h, shot)) std::fprintf(stdout, "Saved screenshot %s\n", shot.string().c_str());
                    else std::fprintf(stderr, "Could not save screenshot %s\n", shot.string().c_str());
                    if (game->quit_after_shot()) glfwSetWindowShouldClose(window, GLFW_TRUE);
                }
                glfwSwapBuffers(window);
            }
            const double seconds = glfwGetTime() - start;
            if (seconds > 0.0) std::fprintf(stdout, "Average %.1f FPS over %.0f s\n", static_cast<double>(frames) / seconds, seconds);
        }
        glfwSetWindowUserPointer(window, nullptr);
    }  // GPU resources are released here, while the GL context still exists.

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return code;
}

}  // namespace app
