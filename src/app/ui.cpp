#include "app/ui.hpp"

#include <algorithm>
#include <cstdio>

#include <imgui.h>

#include "app/locations.hpp"

namespace app {

UiActions Ui::draw(const UiReadout& r, UiSettings& settings) {
    UiActions actions;

    if (r.waiting_for_terrain) {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.4f),
                                ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowBgAlpha(0.6f);
        ImGui::Begin("##loading", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs);
        ImGui::Text("Downloading terrain...  %d loaded, %d downloading, %d queued", r.tiles.loaded, r.tiles.downloading,
                    r.tiles.queued);
        if (!r.tiles.last_error.empty()) ImGui::TextColored(ImVec4(1, 0.6f, 0.4f, 1), "%s", r.tiles.last_error.c_str());
        ImGui::End();
    }

    ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(360, 0), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.82f);
    if (!ImGui::Begin("geodrive", &show_panel_)) {
        ImGui::End();
        return actions;
    }

    ImGui::Text("%.5f, %.5f", r.position.lat_deg, r.position.lon_deg);
    ImGui::Text("Elevation %.0f m   Heading %03.0f deg", r.elevation_m, r.heading_deg);
    ImGui::Text("Speed %.0f km/h", r.speed_kmh);
    ImGui::Separator();

    if (ImGui::CollapsingHeader("Go anywhere", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::SetNextItemWidth(140);
        ImGui::InputDouble("Latitude", &goto_lat_, 0.0, 0.0, "%.5f");
        ImGui::SetNextItemWidth(140);
        ImGui::InputDouble("Longitude", &goto_lon_, 0.0, 0.0, "%.5f");
        goto_lat_ = std::clamp(goto_lat_, -geo::kMaxLatitudeDeg, geo::kMaxLatitudeDeg);
        goto_lon_ = std::clamp(goto_lon_, -180.0, 180.0);
        if (ImGui::Button("Drive here")) actions.teleport = geo::LatLon{goto_lat_, goto_lon_};
        ImGui::SameLine();
        if (ImGui::Button("Use current position")) {
            goto_lat_ = r.position.lat_deg;
            goto_lon_ = r.position.lon_deg;
        }
        ImGui::Spacing();
        for (std::size_t i = 0; i < kPlaces.size(); ++i) {
            char label[96];
            std::snprintf(label, sizeof(label), "%zu  %s", i + 1, kPlaces[i].name);
            if (ImGui::Selectable(label)) {
                actions.teleport = kPlaces[i].where;
                actions.teleport_heading_deg = kPlaces[i].heading_deg;
            }
        }
    }

    if (ImGui::CollapsingHeader("View")) {
        ImGui::Checkbox("Free camera (C)", &settings.free_camera);
        ImGui::Checkbox("Wireframe terrain", &settings.wireframe);
        if (ImGui::Button("Flip vehicle upright (R)")) actions.reset_vehicle = true;
    }

    if (ImGui::CollapsingHeader("Controls")) {
        ImGui::TextUnformatted(
            "W / Up      accelerate\n"
            "S / Down    brake, then reverse\n"
            "A D / Left Right   steer\n"
            "Space       handbrake\n"
            "R           flip upright\n"
            "C           free camera on/off\n"
            "1-9         jump to a famous place\n"
            "Right mouse drag   look around\n"
            "Mouse wheel        zoom\n"
            "\n"
            "Free camera: W A S D move, Q E down/up,\n"
            "Shift = fast, right mouse drag = look");
    }

    if (ImGui::CollapsingHeader("Terrain streaming")) {
        ImGui::Text("Tiles loaded %d, downloading %d, queued %d, failed %d", r.tiles.loaded, r.tiles.downloading,
                    r.tiles.queued, r.tiles.failed);
        if (!r.tiles.last_error.empty()) ImGui::TextWrapped("Last error: %s", r.tiles.last_error.c_str());
        ImGui::Text("%.0f FPS", r.fps);
    }

    if (ImGui::CollapsingHeader("Data credits")) {
        ImGui::TextWrapped(
            "Elevation: Terrain Tiles on AWS Open Data (Mapzen terrarium format; SRTM, GMTED2010, ETOPO1, "
            "and other public sources).");
        ImGui::TextWrapped(
            "Imagery: Sentinel-2 cloudless 2020 by EOX IT Services GmbH (contains modified Copernicus "
            "Sentinel data 2020), licensed CC BY-NC-SA 4.0.");
    }

    ImGui::End();
    return actions;
}

}  // namespace app
