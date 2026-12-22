#pragma once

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

} // namespace renut::physics
