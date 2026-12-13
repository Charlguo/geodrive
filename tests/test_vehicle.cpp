#include <gtest/gtest.h>

#include <cmath>

#include <glm/geometric.hpp>

#include "core/geo.hpp"
#include "core/vehicle.hpp"

using sim::GroundQuery;
using sim::Vehicle;
using sim::VehicleInput;
using terrain::HeightSample;

namespace {

constexpr double kDt = 1.0 / 120.0;

// Plane through the origin rising `slope` metres per metre eastward.
class SlopedGround : public GroundQuery {
public:
    explicit SlopedGround(double slope = 0.0) : slope_(slope) {}
    std::optional<HeightSample> ground_at(double x, double) const override {
        HeightSample s;
        s.height = slope_ * x;
        s.normal = glm::normalize(glm::dvec3(-slope_, 1.0, 0.0));
        return s;
    }

private:
    double slope_;
};

class NoGround : public GroundQuery {
public:
    std::optional<HeightSample> ground_at(double, double) const override { return std::nullopt; }
};

void run(Vehicle& v, const GroundQuery& g, const VehicleInput& in, double seconds) {
    for (int i = 0; i < static_cast<int>(seconds / kDt); ++i) v.step(kDt, in, g);
}

double expected_ride_height(const sim::VehicleParams& p) {
    const double static_compression = p.mass_kg * 9.81 / 4.0 / p.spring_k;
    return -p.wheel_mount.y + (p.suspension_rest - static_compression) + p.wheel_radius;
}

}  // namespace

TEST(Vehicle, SettlesAtRideHeightOnFlatGround) {
    Vehicle v;
    v.reset({0, 3.0, 0}, 0.0);
    run(v, SlopedGround(), {}, 5.0);
    EXPECT_LT(glm::length(v.velocity()), 0.02);
    EXPECT_GT(v.up().y, 0.9999);
    EXPECT_NEAR(v.position().y, expected_ride_height(v.params()), 0.03);
    for (const auto& w : v.wheels()) EXPECT_TRUE(w.contact);
}

TEST(Vehicle, ThrottleDrivesNorthAtHeadingZero) {
    Vehicle v;
    v.reset({0, 1.3, 0}, 0.0);
    run(v, SlopedGround(), {}, 1.0);
    VehicleInput in;
    in.throttle = 1.0;
    run(v, SlopedGround(), in, 4.0);
    EXPECT_GT(v.forward_speed(), 15.0);
    EXPECT_LT(v.position().z, -30.0);         // north is -z
    EXPECT_NEAR(v.position().x, 0.0, 0.5);    // went straight
    EXPECT_GT(v.up().y, 0.99);
}

TEST(Vehicle, BrakesStopTheVehicle) {
    Vehicle v;
    v.reset({0, 1.3, 0}, 0.0);
    VehicleInput go;
    go.throttle = 1.0;
    run(v, SlopedGround(), go, 4.0);
    VehicleInput stop;
    stop.brake = 1.0;
    run(v, SlopedGround(), stop, 6.0);
    EXPECT_LT(std::abs(v.forward_speed()), 0.1);
}

TEST(Vehicle, SteeringRightTurnsClockwise) {
    Vehicle v;
    v.reset({0, 1.3, 0}, 0.0);
    VehicleInput in;
    in.throttle = 0.4;
    in.steer = 1.0;
    run(v, SlopedGround(), in, 3.0);
    EXPECT_GT(v.heading(), 0.3);
    EXPECT_GT(v.position().x, 1.0);  // drifted east
}

TEST(Vehicle, HeadingRoundTrips) {
    Vehicle v;
    for (double h : {0.0, 0.5, 1.5707963, -2.0, 3.0}) {
        v.reset({0, 1, 0}, h);
        EXPECT_NEAR(v.heading(), h, 1e-9);
    }
    v.reset({0, 1, 0}, 1.5707963267948966);
    EXPECT_NEAR(v.forward().x, 1.0, 1e-9);  // heading pi/2 faces east
}

TEST(Vehicle, HoldsPositionWhenParkedOnAHill) {
    // 15-degree slope, parked facing uphill with no input.
    const SlopedGround hill(std::tan(15.0 * 3.14159265358979 / 180.0));
    Vehicle v;
    v.reset({0, 1.4, 0}, 1.5707963267948966);
    run(v, hill, {}, 6.0);
    EXPECT_LT(glm::length(v.velocity()), 0.15);
    EXPECT_LT(std::abs(v.position().x), 1.0);
}

TEST(Vehicle, WaitsWhenGroundIsUnknown) {
    Vehicle v;
    v.reset({10, 50, 20}, 0.0);
    EXPECT_FALSE(v.step(kDt, {}, NoGround()));
    EXPECT_EQ(v.position(), glm::dvec3(10, 50, 20));
}

TEST(Vehicle, RebaseKeepsTheVehicleAtTheSameLatLon) {
    // The game re-centres its local frame on the vehicle every 20 km. The vehicle must not move on Earth.
    const geo::WorldFrame a = geo::WorldFrame::centred_on({46.0, 7.7});
    Vehicle v;
    v.reset({25000.0, 1500.0, -12000.0}, 0.7);
    const geo::LatLon before = a.to_latlon(v.position().x, v.position().z);
    const geo::LatLon wheel_before = a.to_latlon(v.wheels()[0].centre.x, v.wheels()[0].centre.z);

    const geo::WorldFrame b = geo::WorldFrame::centred_on(before);
    v.rebase({-v.position().x, 0.0, -v.position().z}, b.k / a.k);

    EXPECT_NEAR(v.position().x, 0.0, 1e-9);
    EXPECT_NEAR(v.position().z, 0.0, 1e-9);
    EXPECT_NEAR(v.position().y, 1500.0, 1e-9);
    const geo::LatLon after = b.to_latlon(v.position().x, v.position().z);
    const geo::LatLon wheel_after = b.to_latlon(v.wheels()[0].centre.x, v.wheels()[0].centre.z);
    EXPECT_NEAR(after.lat_deg, before.lat_deg, 1e-9);
    EXPECT_NEAR(after.lon_deg, before.lon_deg, 1e-9);
    EXPECT_NEAR(wheel_after.lat_deg, wheel_before.lat_deg, 1e-9);
    EXPECT_NEAR(wheel_after.lon_deg, wheel_before.lon_deg, 1e-9);
}

TEST(Vehicle, FlippedVehicleRestsOnItsRoofInsteadOfFallingThrough) {
    Vehicle v;
    v.reset({0, 2.0, 0}, 0.0);
    // Turn it upside down.
    v.set_orientation(glm::angleAxis(3.14159265358979, glm::dvec3(0, 0, 1)));
    run(v, SlopedGround(), {}, 5.0);
    EXPECT_GT(v.position().y, 0.0);
    EXPECT_LT(glm::length(v.velocity()), 0.2);
}
