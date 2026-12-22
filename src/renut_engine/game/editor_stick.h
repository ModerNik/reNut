#pragma once

namespace renut::game {

// One axis of the left stick, for the vehicle editor. It moves a cell as soon as the stick passes kPush,
// so above about 60 fps it sees a released stick spring past the centre and moves back.
class EditorStickAxis {
public:
  static constexpr float kPush = 0.2f;      // the editor's own threshold
  static constexpr double kRebound = 0.1;   // seconds after a push that an opposite one is doubted
  static constexpr double kDeliberate = 0.04;  // ... until it has lasted this long

  // The stick for this frame: 0 while it may only be springing back.
  float Filter(float value, double dt) {
    const int side = value > kPush ? 1 : value < -kPush ? -1 : 0;
    if (side == 0) {
      opposite_ = 0;
      released_ += dt;
      return value;
    }
    if (side == -side_ && released_ < kRebound) {
      opposite_ += dt;
      if (opposite_ < kDeliberate)
        return 0;
    }
    side_ = side;
    released_ = opposite_ = 0;
    return value;
  }

private:
  int side_ = 0;         // the last push let through
  double released_ = 0;  // seconds since it ended
  double opposite_ = 0;  // seconds the push after it has lasted
};

} // namespace renut::game
