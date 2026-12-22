#pragma once

#include <algorithm>
#include <cmath>

#include "renut_engine/game/frame_rate.h"

namespace renut::physics {

// A vehicle's throttle moves towards the trigger each frame, and the game zeroes one below
// kThrottleSnap. Above about 151 fps the first step from rest is below it even at full
// trigger, so the throttle never left 0.
inline constexpr double kThrottleSnap = 0.01;

// One step of the game's smoothing: what is left of the gap after 1/60 s is 0.938 of it when
// easing off, else 0.975.
inline double StepThrottle(double throttle, double target, double dt) {
    const bool easing = throttle * target >= 0 && std::abs(target) < std::abs(throttle);
    return throttle + (target - throttle) * (1 - std::pow(easing ? 0.938 : 0.975, dt * 60));
}

// The throttle to keep where the game zeroed it: 0 only if a 30 fps frame would have been
// zeroed too, so the trigger's dead zone is the console's at any frame rate.
inline double KeepThrottle(double throttle, double target, double dt) {
    if (std::abs(StepThrottle(throttle, target, std::max(dt, kConsoleFrame))) < kThrottleSnap)
        return 0;
    return StepThrottle(throttle, target, dt);
}

// The wheeled controller's target: the trigger, but at least a tenth of the throttle.
inline double GroundTarget(double throttle, double trigger) {
    const double least = std::abs(throttle) * 0.1;
    if (trigger < 0)
        return std::min(trigger, -least);
    return std::max(trigger, least);
}

} // namespace renut::physics
