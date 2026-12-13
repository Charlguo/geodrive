#include "app/camera.hpp"

#include <algorithm>
#include <cmath>

#include <glm/geometric.hpp>

namespace app {

namespace {
constexpr double kPi = 3.14159265358979323846;

glm::dvec3 direction(double yaw, double pitch) {
    return {std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
}
}  // namespace

double angle_diff(double a, double b) {
    double d = std::fmod(a - b + kPi, 2.0 * kPi);
    if (d < 0) d += 2.0 * kPi;
    return d - kPi;
}

void ChaseCamera::orbit(double dyaw, double dpitch) {
    orbit_yaw_ += dyaw;
    pitch_ = std::clamp(pitch_ + dpitch, -0.15, 1.45);
}

void ChaseCamera::zoom(double steps) { distance_ = std::clamp(distance_ * std::pow(0.88, steps), 5.0, 400.0); }

CameraPose ChaseCamera::update(double dt, const glm::dvec3& target, double heading, double speed) {
    // Drift the user's orbit back behind the vehicle while driving.
    if (std::abs(speed) > 3.0) orbit_yaw_ *= std::exp(-dt * 0.7);
    const double desired = heading + orbit_yaw_;
    yaw_ += angle_diff(desired, yaw_) * std::min(1.0, dt * 4.0);

    CameraPose pose;
    pose.position = target - direction(yaw_, -pitch_) * distance_;
    pose.forward = glm::normalize(target - pose.position);
    return pose;
}

void FreeCamera::place(const CameraPose& pose) {
    position_ = pose.position;
    yaw_ = std::atan2(pose.forward.x, -pose.forward.z);
    pitch_ = std::asin(std::clamp(pose.forward.y, -1.0, 1.0));
}

void FreeCamera::look(double dyaw, double dpitch) {
    yaw_ += dyaw;
    pitch_ = std::clamp(pitch_ + dpitch, -1.5, 1.5);
}

void FreeCamera::move(double dt, double forward, double right, double up, bool fast) {
    // Speed grows with altitude so flying over continents stays practical.
    const double speed = std::max(40.0, std::abs(position_.y) * 0.5) * (fast ? 8.0 : 1.0);
    const glm::dvec3 f = direction(yaw_, pitch_);
    const glm::dvec3 r(std::cos(yaw_), 0.0, std::sin(yaw_));
    position_ += (f * forward + r * right + glm::dvec3(0.0, 1.0, 0.0) * up) * speed * dt;
}

void FreeCamera::rebase(const glm::dvec3& offset, double horizontal_scale) {
    position_ += offset;
    position_.x *= horizontal_scale;
    position_.z *= horizontal_scale;
}

CameraPose FreeCamera::pose() const {
    CameraPose p;
    p.position = position_;
    p.forward = direction(yaw_, pitch_);
    return p;
}

}  // namespace app
