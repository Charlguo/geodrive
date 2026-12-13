#pragma once
// On-screen panel (Dear ImGui): position readout, teleport, settings, credits.

#include <optional>

#include "app/tile_manager.hpp"
#include "core/geo.hpp"

namespace app {

struct UiReadout {
    geo::LatLon position;
    double elevation_m = 0.0;
    double speed_kmh = 0.0;
    double heading_deg = 0.0;
    bool waiting_for_terrain = false;
    TileStats tiles;
    double fps = 0.0;
};

struct UiSettings {
    bool free_camera = false;
    bool wireframe = false;
};

struct UiActions {
    std::optional<geo::LatLon> teleport;
    double teleport_heading_deg = 0.0;
    bool reset_vehicle = false;
};

class Ui {
public:
    UiActions draw(const UiReadout& readout, UiSettings& settings);

private:
    double goto_lat_ = 37.7219;
    double goto_lon_ = -119.6390;
    bool show_panel_ = true;
};

}  // namespace app
