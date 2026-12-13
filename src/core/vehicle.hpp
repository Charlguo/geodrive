#pragma once
// Raycast-suspension vehicle: a rigid-body chassis held up by four spring-damper wheels,
// with simple tyre friction. Units: metres, kilograms, seconds, newtons.
//
// World frame: x = east, y = up, z = south. Body frame: x = right, y = up, -z = forward.

#include <array>
#include <optional>

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include "core/heightfield.hpp"

namespace sim {

using terrain::HeightSample;

// Anything that can report the ground height and normal at a world position.
class GroundQuery {
public:
    virtual ~GroundQuery() = default;
    virtual std::optional<HeightSample> ground_at(double x, double z) const = 0;
};

struct VehicleParams {
    double mass_kg = 1900.0;
    glm::dvec3 half_extents{1.05, 0.55, 2.3};      // chassis box
    glm::dvec3 wheel_mount{0.95, -0.25, 1.45};     // |x|, y, |z| of the four suspension mounts (body frame)
    double wheel_radius = 0.55;
    double wheel_width = 0.45;
    double suspension_rest = 0.65;                 // longest suspension (mount to wheel centre)
    double spring_k = 26000.0;                     // N/m per wheel
    double damper_c = 3600.0;                      // N/(m/s) per wheel
    double bump_stop_k = 150000.0;                 // N/m once the suspension bottoms out
    double max_steer_rad = 0.6;
    double steer_rate = 2.5;                       // rad/s
    double engine_force_n = 11000.0;               // total, all-wheel drive
    double engine_power_w = 260000.0;
    double brake_force_n = 18000.0;                // total
    double tyre_mu = 1.1;
    double lateral_stiffness = 9000.0;             // N per m/s of side-slip, per wheel
    double rolling_resistance = 40.0;              // N per m/s, per wheel
    double drag = 2.0;                             // N per (m/s)^2
    double tyre_force_height = 0.45;               // 0 = forces at the contact patch, 1 = at the mount
    double chassis_k = 120000.0;                   // body-ground contact stiffness (when flipped or bottomed out)
    double chassis_c = 12000.0;
};

struct VehicleInput {
    double throttle = 0.0;  // -1 (full reverse) .. 1 (full forward)
    double brake = 0.0;     // 0 .. 1
    double steer = 0.0;     // -1 (left) .. 1 (right)
    bool handbrake = false;
};

struct WheelState {
    glm::dvec3 centre{0.0};  // world position of the wheel centre
    double compression = 0.0;
    double spin = 0.0;       // rolling angle, radians
    double steer = 0.0;      // radians, positive = right
    bool contact = false;
};

class Vehicle {
public:
    static constexpr int kFrontLeft = 0;
    static constexpr int kFrontRight = 1;
    static constexpr int kRearLeft = 2;
    static constexpr int kRearRight = 3;

    explicit Vehicle(const VehicleParams& params = {});

    // Place the vehicle upright and at rest. heading: 0 = north, positive = clockwise (east = +pi/2).
    void reset(const glm::dvec3& position, double heading_rad);

    // Advance by dt seconds. Returns false and does nothing if the ground under the vehicle is unknown
    // (for example, its terrain tile has not loaded yet).
    bool step(double dt, const VehicleInput& input, const GroundQuery& ground);

    // Move the whole vehicle (used when the world frame is re-centred): add offset, then scale x and z.
    void rebase(const glm::dvec3& offset, double horizontal_scale);

    void set_orientation(const glm::dquat& q) { orientation_ = glm::normalize(q); }

    const VehicleParams& params() const { return params_; }
    const glm::dvec3& position() const { return position_; }
    const glm::dquat& orientation() const { return orientation_; }
    const glm::dvec3& velocity() const { return velocity_; }
    const glm::dvec3& angular_velocity() const { return angular_velocity_; }
    const std::array<WheelState, 4>& wheels() const { return wheels_; }

    glm::dvec3 forward() const;
    glm::dvec3 up() const;
    glm::dvec3 right() const;
    double heading() const;        // radians, 0 = north, clockwise positive
    double forward_speed() const;  // m/s along the forward axis

    static glm::dquat heading_to_orientation(double heading_rad);

private:
    glm::dvec3 mount_body(int wheel) const;

    VehicleParams params_;
    glm::dvec3 position_{0.0};
    glm::dquat orientation_{1.0, 0.0, 0.0, 0.0};
    glm::dvec3 velocity_{0.0};
    glm::dvec3 angular_velocity_{0.0};
    glm::dvec3 inertia_{1.0};  // principal moments, body frame
    double steer_angle_ = 0.0;
    std::array<WheelState, 4> wheels_{};
};

}  // namespace sim
