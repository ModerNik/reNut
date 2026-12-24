#pragma once

#include <algorithm>
#include <cmath>

namespace renut::physics {

// The game's own per-frame constants are meant for the console's 30 fps. These turn one into
// its share for a frame of dt seconds, so it has the same effect per second at any frame rate.
// At 30 fps or below, or with no frame time, it stays the game's.
inline constexpr double kConsoleFrame = 1.0 / 30;

inline double FrameShare(double dt, double console = kConsoleFrame) {
    return dt > 0 && dt < console ? dt / console : 1;
}

// x *= keep
inline double FrameKeep(double keep, double share) {
    return keep > 0 && keep < 1 ? std::pow(keep, share) : keep;
}

// x += (target - x) * gain
inline double FrameGain(double gain, double share) {
    return gain > 0 && gain < 1 ? 1 - std::pow(1 - gain, share) : gain;
}

// A count of frames, in console frames. The margin is for a frame time just under 1/30 s.
inline int FrameCount(int frames, double share) {
    return int(frames * share + 0.01);
}

// How long a character has stood on ground too steep for it, since it last landed. The game lets it stand
// there 0.5 s in total, and a jump off takes a few frames whatever their length, so short frames made
// jumping up a slope almost free. The first frames count as console frames until real time catches up.
class SteepTouch {
public:
    // A frame on steep ground: how much of the 0.5 s it takes.
    double Stand(double dt) {
        const double before = Counted();
        time_ += dt;
        ++frames_;
        return Counted() - before;
    }

    // A frame in the air or on any ground. True when it has left the ground: the next touch is a new one.
    bool Update(bool on_ground, double dt) {
        air_ = on_ground ? 0 : air_ + dt;
        return air_ > kLeftGround;
    }

    int frames() const { return frames_; }
    double time() const { return time_; }

private:
    static constexpr int kJumpFrames = 3;           // the landing, the walk that jumps, the takeoff
    static constexpr double kLeftGround = 0.05;     // longer than a bump, shorter than any jump

    double Counted() const { return std::max(time_, std::min(frames_, kJumpFrames) * kConsoleFrame); }

    double time_ = 0, air_ = 0;
    int frames_ = 0;
};

} // namespace renut::physics
