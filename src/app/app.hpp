#pragma once

#include <filesystem>

#include "core/geo.hpp"

namespace app {

struct Options {
    geo::LatLon start{37.7219, -119.6390};  // Yosemite Valley
    double start_heading_deg = 70.0;
    std::filesystem::path cache_dir;        // empty = platform default
    int threads = 4;

    // Automation (demos and checks): hold the throttle, and/or save one screenshot and quit once the
    // vehicle has landed, the terrain has finished loading, and `screenshot_delay` more seconds passed.
    bool autodrive = false;
    bool aerial = false;  // start in the free camera, high above the vehicle
    std::filesystem::path screenshot;
    double screenshot_delay = 3.0;
};

// Opens the window and runs the game until it is closed. Returns a process exit code.
int run(const Options& options);

}  // namespace app
