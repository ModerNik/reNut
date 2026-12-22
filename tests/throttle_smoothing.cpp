#include "renut_engine/game/throttle_smoothing.h"

#include <cstdio>
#include <cstdlib>

using namespace renut::physics;

static void Check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

// A frame of the game's own code, then the hook's correction.
static double Frame(double throttle, double trigger, double dt, bool fixed, bool ground) {
    const double target = ground ? GroundTarget(throttle, trigger) : trigger;
    const double next = StepThrottle(throttle, target, dt);
    if (std::abs(next) >= kThrottleSnap)
        return next;
    return fixed ? KeepThrottle(throttle, target, dt) : 0;
}

static double Run(double throttle, double trigger, int hz, double seconds, bool fixed, bool ground) {
    for (int i = 0; i < int(hz * seconds + 0.5); ++i)
        throttle = Frame(throttle, trigger, 1.0 / hz, fixed, ground);
    return throttle;
}

int main() {
    Check(Run(0, 1, 240, 2, false, false) == 0, "the original no longer sticks at 240 fps");
    Check(Run(0, 1, 144, 2, false, false) > 0.9, "the original sticks at 144 fps");
    for (bool ground : {false, true}) {
        for (int hz : {30, 60, 120, 144, 165, 240, 480, 1000}) {
            for (double trigger : {1.0, 0.5, 0.25, 0.1, -0.25, -1.0}) {
                const double console = Run(0, trigger, 30, 1, false, ground);
                const double ours = Run(0, trigger, hz, 1, true, ground);
                Check(std::abs(ours - console) < 0.001, "throttle differs from 30 fps");
            }
            Check(Run(1, 0, hz, 5, true, ground) == 0, "released throttle does not reach 0");
            Check(Run(0, 0, hz, 1, true, ground) == 0, "throttle without a trigger");
            Check(Run(1, -1, hz, 5, true, ground) < -0.9, "throttle sticks when reversing");
        }
    }
    Check(KeepThrottle(0.005, 1, 0) == 0.005, "a zero-length frame lost the throttle");
    std::puts("Throttle checks passed.");
}
