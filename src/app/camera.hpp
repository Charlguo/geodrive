#pragma once
// Chase camera that follows the vehicle, and a free-flying camera for looking around.
// Positions are world-frame doubles (x east, y up, z south).

#include <glm/vec3.hpp>

namespace app {

struct CameraPose {
    glm::dvec3 position{0.0};
    glm::dvec3 forward{0.0, 0.0, -1.0};
    glm::dvec3 up{0.0, 1.0, 0.0};
};

class ChaseCamera {
public:
    void snap_to(double heading) { yaw_ = heading; }
    void orbit(double dyaw, double dpitch);
    void zoom(double steps);

    // target = point to look at; heading = vehicle heading (0 = north, clockwise).
    CameraPose update(double dt, const glm::dvec3& target, double heading, double speed);

private:
    double yaw_ = 0.0;        // smoothed camera heading
    double orbit_yaw_ = 0.0;  // user offset from the vehicle heading
    double pitch_ = 0.28;
    double distance_ = 13.0;
};

class FreeCamera {
public:
    void place(const CameraPose& pose);
    void look(double dyaw, double dpitch);
    // Axes in [-1, 1]: forward, right, up.
    void move(double dt, double forward, double right, double up, bool fast);
    void rebase(const glm::dvec3& offset, double horizontal_scale);
    void set_min_height(double h) { if (position_.y < h) position_.y = h; }
    CameraPose pose() const;

private:
    glm::dvec3 position_{0.0, 100.0, 0.0};
    double yaw_ = 0.0;
    double pitch_ = -0.2;
};

// Shortest signed difference between two angles, in (-pi, pi].
double angle_diff(double a, double b);

}  // namespace app
