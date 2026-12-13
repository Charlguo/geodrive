#pragma once

#include <array>

#include "core/geo.hpp"

namespace app {

struct Place {
    const char* name;
    geo::LatLon where;
    double heading_deg;  // which way the vehicle faces on arrival
};

// Starting points with dramatic terrain. Press 1-9 in game, or pick one in the panel.
inline constexpr std::array<Place, 9> kPlaces = {{
    {"Yosemite Valley, USA", {37.7219, -119.6390}, 70.0},
    {"Grand Canyon (South Rim), USA", {36.0544, -112.1401}, 0.0},
    {"Zermatt / Matterhorn, Switzerland", {46.0207, 7.7491}, 232.0},
    {"Monument Valley, USA", {36.9980, -110.0985}, 180.0},
    {"Banff, Canadian Rockies", {51.1784, -115.5708}, 300.0},
    {"Geiranger Fjord, Norway", {62.1008, 7.2059}, 250.0},
    {"Mauna Kea, Hawaii", {19.8207, -155.4681}, 0.0},
    {"Everest Base Camp, Nepal", {28.0026, 86.8528}, 30.0},
    {"Torres del Paine, Chile", {-50.9423, -73.4068}, 0.0},
}};

}  // namespace app
