#include "core/vehicle.hpp"

#include <algorithm>
#include <cmath>

#include <glm/geometric.hpp>
#include <glm/mat3x3.hpp>

namespace sim {

namespace {
constexpr double kGravity = 9.81;
constexpr double kParkingHoldGain = 20000.0;  // N per m/s per wheel when idle and nearly stopped
constexpr double kBrakeGain = 6000.0;         // N per m/s per wheel before the brake saturates
constexpr double kAngularDamping = 0.15;      // 1/s

double clamp_abs(double v, double limit) { return std::clamp(v, -limit, limit); }
}  // namespace

Vehicle::Vehicle(const VehicleParams& params) : params_(params) {
    const glm::dvec3 full = params_.half_extents * 2.0;
    const double m = params_.mass_kg / 12.0;
    inertia_ = {m * (full.y * full.y + full.z * full.z),   // pitch (about x)
                m * (full.x * full.x + full.z * full.z),   // yaw (about y)
                m * (full.x * full.x + full.y * full.y)};  // roll (about z)
    reset(glm::dvec3(0.0), 0.0);
}

glm::dquat Vehicle::heading_to_orientation(double heading_rad) {
    return glm::angleAxis(-heading_rad, glm::dvec3(0.0, 1.0, 0.0));
}

void Vehicle::reset(const glm::dvec3& position, double heading_rad) {
    position_ = position;
    orientation_ = heading_to_orientation(heading_rad);
    velocity_ = glm::dvec3(0.0);
    angular_velocity_ = glm::dvec3(0.0);
    steer_angle_ = 0.0;
    for (int w = 0; w < 4; ++w) {
        wheels_[w].centre = position_ + orientation_ * (mount_body(w) - glm::dvec3(0.0, params_.suspension_rest, 0.0));
        wheels_[w].compression = 0.0;
        wheels_[w].contact = false;
        wheels_[w].steer = 0.0;
    }
}

void Vehicle::rebase(const glm::dvec3& offset, double horizontal_scale) {
    const auto move = [&](glm::dvec3& p) {
        p += offset;
        p.x *= horizontal_scale;
        p.z *= horizontal_scale;
    };
    move(position_);
    for (auto& w : wheels_) move(w.centre);
}

glm::dvec3 Vehicle::mount_body(int wheel) const {
    const bool front = wheel == kFrontLeft || wheel == kFrontRight;
    const bool left = wheel == kFrontLeft || wheel == kRearLeft;
    const glm::dvec3& m = params_.wheel_mount;
    return {left ? -m.x : m.x, m.y, front ? -m.z : m.z};
}

glm::dvec3 Vehicle::forward() const { return orientation_ * glm::dvec3(0.0, 0.0, -1.0); }
glm::dvec3 Vehicle::up() const { return orientation_ * glm::dvec3(0.0, 1.0, 0.0); }
glm::dvec3 Vehicle::right() const { return orientation_ * glm::dvec3(1.0, 0.0, 0.0); }

double Vehicle::heading() const {
    const glm::dvec3 f = forward();
    return std::atan2(f.x, -f.z);
}

double Vehicle::forward_speed() const { return glm::dot(velocity_, forward()); }

bool Vehicle::step(double dt, const VehicleInput& input, const GroundQuery& ground) {
    if (!ground.ground_at(position_.x, position_.z)) return false;

    const VehicleParams& p = params_;
    const glm::dmat3 rot = glm::mat3_cast(orientation_);
    const glm::dvec3 up_dir = rot * glm::dvec3(0.0, 1.0, 0.0);
    const double speed = glm::length(velocity_);

    // Steering eases towards the target, with less lock at speed so the truck stays drivable.
    const double target_steer = std::clamp(input.steer, -1.0, 1.0) * p.max_steer_rad / (1.0 + std::abs(forward_speed()) / 15.0);
    const double max_delta = p.steer_rate * dt;
    steer_angle_ += std::clamp(target_steer - steer_angle_, -max_delta, max_delta);

    glm::dvec3 force(0.0, -p.mass_kg * kGravity, 0.0);
    glm::dvec3 torque(0.0);
    const auto apply = [&](const glm::dvec3& f, const glm::dvec3& at) {
        force += f;
        torque += glm::cross(at - position_, f);
    };

    const double throttle = std::clamp(input.throttle, -1.0, 1.0);
    const double ray_length = p.suspension_rest + p.wheel_radius;

    for (int w = 0; w < 4; ++w) {
        WheelState& ws = wheels_[w];
        const bool front = w == kFrontLeft || w == kFrontRight;
        const glm::dvec3 mount = position_ + rot * mount_body(w);
        ws.steer = front ? steer_angle_ : 0.0;
        ws.contact = false;

        const std::optional<HeightSample> g = ground.ground_at(mount.x, mount.z);
        double travel = ray_length;  // distance from mount to ground along -up
        const double facing = g ? glm::dot(g->normal, up_dir) : 0.0;
        if (g && facing > 0.2) travel = g->normal.y * (mount.y - g->height) / facing;

        if (!g || facing <= 0.2 || travel >= ray_length) {
            ws.compression = 0.0;
            ws.centre = mount - up_dir * p.suspension_rest;
            continue;
        }

        // Suspension: spring + damper along the body's up axis.
        const glm::dvec3 normal = g->normal;
        const glm::dvec3 contact = mount - up_dir * travel;
        const glm::dvec3 point_velocity = velocity_ + glm::cross(angular_velocity_, contact - position_);
        const double length = travel - p.wheel_radius;
        const double compression = p.suspension_rest - length;
        double load = p.spring_k * compression - p.damper_c * glm::dot(point_velocity, up_dir);
        if (length < 0.0) load += p.bump_stop_k * -length;
        load = std::max(load, 0.0);
        apply(up_dir * load, contact);

        ws.contact = true;
        ws.compression = std::min(compression, p.suspension_rest);
        ws.centre = mount - up_dir * std::max(length, 0.0);

        // Tyre axes on the ground plane.
        const glm::dvec3 body_dir(std::sin(ws.steer), 0.0, -std::cos(ws.steer));
        glm::dvec3 wheel_fwd = rot * body_dir;
        wheel_fwd = glm::normalize(wheel_fwd - normal * glm::dot(wheel_fwd, normal));
        const glm::dvec3 wheel_side = glm::normalize(glm::cross(wheel_fwd, normal));
        const double v_long = glm::dot(point_velocity, wheel_fwd);
        const double v_lat = glm::dot(point_velocity, wheel_side);

        // Longitudinal: engine (power-limited), brakes, idle hold, rolling resistance.
        const double engine = std::min(p.engine_force_n, p.engine_power_w / std::max(std::abs(v_long), 1.0));
        double fx = throttle * engine * (throttle < 0.0 ? 0.5 : 1.0) / 4.0;
        fx -= clamp_abs(v_long * kBrakeGain, p.brake_force_n / 4.0) * std::clamp(input.brake, 0.0, 1.0);
        if (input.handbrake && !front) fx -= clamp_abs(v_long * kBrakeGain, p.brake_force_n / 4.0);
        if (std::abs(throttle) < 0.01 && std::abs(v_long) < 1.0) fx -= v_long * kParkingHoldGain;
        fx -= v_long * p.rolling_resistance;

        // Lateral grip (the handbrake lets the rear slide).
        const double grip = (input.handbrake && !front) ? 0.3 : 1.0;
        double fy = -v_lat * p.lateral_stiffness * grip;

        // Friction circle.
        const double max_friction = p.tyre_mu * load * grip;
        const double magnitude = std::hypot(fx, fy);
        if (magnitude > max_friction && magnitude > 0.0) {
            fx *= max_friction / magnitude;
            fy *= max_friction / magnitude;
        }
        apply(wheel_fwd * fx + wheel_side * fy, contact + up_dir * (p.tyre_force_height * travel));

        ws.spin += v_long / p.wheel_radius * dt;
    }

    // Chassis corners touching the ground (rolled over or bottomed out).
    for (int c = 0; c < 8; ++c) {
        const glm::dvec3 local((c & 1) ? p.half_extents.x : -p.half_extents.x,
                               (c & 2) ? p.half_extents.y : -p.half_extents.y,
                               (c & 4) ? p.half_extents.z : -p.half_extents.z);
        const glm::dvec3 corner = position_ + rot * local;
        const std::optional<HeightSample> g = ground.ground_at(corner.x, corner.z);
        if (!g) continue;
        const double depth = (g->height - corner.y) * g->normal.y;
        if (depth <= 0.0) continue;
        const glm::dvec3 vc = velocity_ + glm::cross(angular_velocity_, corner - position_);
        const double vn = glm::dot(vc, g->normal);
        const double fn = std::max(p.chassis_k * depth - p.chassis_c * vn, 0.0);
        glm::dvec3 friction = -(vc - g->normal * vn) * 8000.0;
        const double limit = 0.6 * fn;
        if (glm::length(friction) > limit) friction = glm::normalize(friction) * limit;
        apply(g->normal * fn + friction, corner);
    }

    force -= velocity_ * (p.drag * speed);

    // Semi-implicit Euler.
    velocity_ += force / p.mass_kg * dt;
    position_ += velocity_ * dt;

    const glm::dvec3 local_torque = glm::transpose(rot) * torque;
    angular_velocity_ += rot * (local_torque / inertia_) * dt;
    angular_velocity_ *= 1.0 / (1.0 + kAngularDamping * dt);
    const glm::dquat spin(0.0, angular_velocity_.x, angular_velocity_.y, angular_velocity_.z);
    orientation_ = glm::normalize(orientation_ + (spin * orientation_) * (0.5 * dt));
    return true;
}

}  // namespace sim
