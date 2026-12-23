#include "renut_engine/game/frame_rate.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

using namespace renut::physics;

static void Check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

int main() {
    for (double k : {0.04, 0.1, 0.2, 0.5, 0.9375}) {
        for (int hz : {30, 60, 120, 144, 165, 240, 480, 1000}) {
            const double share = FrameShare(1.0 / hz);
            double gained = 0, kept = 1, stepped = 0;
            for (int i = 0; i < hz; ++i) {
                gained += (1 - gained) * FrameGain(k, share);
                kept *= FrameKeep(k, share);
                stepped += k * share;
            }
            Check(std::abs(gained - (1 - std::pow(1 - k, 30))) < 1e-9, "a gain differs from 30 fps after 1 s");
            Check(std::abs(kept - std::pow(k, 30)) < 1e-9, "a damping differs from 30 fps after 1 s");
            Check(std::abs(stepped - k * 30) < 1e-9, "a step differs from 30 fps after 1 s");
            // x * (1 - k) + target * k: the two scaled halves still add up to 1.
            Check(std::abs(FrameGain(k, share) + FrameKeep(1 - k, share) - 1) < 1e-12, "a blend doesn't add up to 1");
        }
        // 30 fps and below, and no frame time: the game's own constant.
        for (double dt : {1.0 / 30, 1.0 / 20, 0.0, -1.0}) {
            Check(FrameGain(k, FrameShare(dt)) == 1 - std::pow(1 - k, 1.0), "a gain changed at 30 fps or below");
            Check(FrameKeep(k, FrameShare(dt)) == k, "a damping changed at 30 fps or below");
        }
    }
    // Instant, off, and out of range constants stay.
    for (double k : {0.0, 1.0, -0.5, 2.0})
        Check(FrameGain(k, 0.1) == k && FrameKeep(k, 0.1) == k, "a constant outside 0 to 1 changed");

    // "More than 10 frames" takes as long as at 30 fps, to within a console frame.
    for (int hz : {30, 60, 144, 240, 1000}) {
        int frames = 0;
        while (FrameCount(frames, FrameShare(float(1.0 / hz))) <= 10)
            ++frames;
        Check(std::abs(double(frames) / hz - 11.0 / 30) < 1.0 / 30, "a wait in frames differs from 30 fps");
    }
    Check(FrameCount(11, FrameShare(0.0333333)) == 11, "a frame just under 1/30 s lost a count");
    Check(FrameShare(1.0 / 120, 1.0 / 60) == 0.5, "a physics step's share");

    // Jumping up a steep slope: 2 frames on the ground per hop use up the 0.5 s in as many hops as at 30 fps.
    for (int hz : {30, 60, 144, 240, 1000}) {
        const double dt = 1.0 / hz;
        double slide = 0;
        int hops = 0;
        for (; slide < 0.5 - 1e-9; ++hops) {
            SteepTouch touch;
            slide += touch.Stand(dt);
            slide += touch.Stand(dt);
        }
        Check(hops == 8, "jumping up a slope lasts longer than at 30 fps");

        // Standing there still takes 0.5 s, and never counts time backwards.
        SteepTouch touch;
        double stood = 0;
        for (int i = 0; i < hz; ++i) {
            const double step = touch.Stand(dt);
            Check(step >= 0, "standing on a slope counted backwards");
            stood += step;
        }
        Check(std::abs(stood - 1) < 1e-9, "a second on a slope isn't a second");

        // A frame without contact is the same touch, a jump starts a new one.
        Check(!touch.Update(false, 1.0 / 60) && !touch.Update(true, dt), "a bump ended a touch");
        bool left = false;
        for (double air = 0; air < 0.1; air += dt)
            left = touch.Update(false, dt);
        Check(left, "a jump didn't end a touch");
    }
    std::puts("Frame rate checks passed.");
}
