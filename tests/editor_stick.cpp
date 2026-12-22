#include "renut_engine/game/editor_stick.h"

#include <cstdio>
#include <cstdlib>
#include <string>

using renut::game::EditorStickAxis;

#define CHECK(x) \
  do { \
    if (!(x)) { \
      std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
      std::exit(1); \
    } \
  } while (0)

// The cells the editor moves ('+' / '-') for a stick over half a second, by its own rule (sub_8262CBE8):
// a push moves as it starts, then every 0.2 s.
template <typename Stick>
std::string Moves(Stick stick, int fps, double phase, bool filtered) {
  EditorStickAxis axis;
  std::string moves;
  const double dt = 1.0 / fps;
  float previous = 0;
  double timer = 0;
  for (double t = phase * dt; t < 0.5; t += dt) {
    const float raw = stick(t);
    const float value = filtered ? axis.Filter(raw, dt) : raw;
    if (timer > 0)
      timer -= dt;
    for (int sign : {1, -1}) {
      if (sign * value > 0.2f && (sign * previous < 0.2f || timer <= 0)) {
        moves += sign > 0 ? '+' : '-';
        timer = 0.2;
      }
    }
    previous = value;
  }
  return moves;
}

int main() {
  // A 0.1 s flick whose release springs back for 20 ms.
  auto flick = [](double t) { return t < 0.1 ? 1.0f : t >= 0.11 && t < 0.13 ? -0.6f : 0.0f; };
  auto flick_left = [&](double t) { return -flick(t); };
  // A quick turn to the other side, held.
  auto reversal = [](double t) { return t < 0.1 ? 1.0f : t >= 0.13 && t < 0.28 ? -1.0f : 0.0f; };
  auto two_taps = [](double t) { return t < 0.08 || (t >= 0.13 && t < 0.2) ? 1.0f : 0.0f; };
  auto held = [](double t) { return t < 0.45 ? 1.0f : 0.0f; };

  CHECK(Moves(flick, 240, 0, false) == "+-");  // the bug
  for (int fps : {30, 60, 120, 144, 240, 500}) {
    for (double phase : {0.0, 0.25, 0.5, 0.75}) {
      CHECK(Moves(flick, fps, phase, true) == "+");
      CHECK(Moves(flick_left, fps, phase, true) == "-");
      CHECK(Moves(reversal, fps, phase, true) == "+-");
      CHECK(Moves(two_taps, fps, phase, true) == "++");
      CHECK(Moves(held, fps, phase, true) == Moves(held, fps, phase, false));
    }
  }
  std::puts("editor stick: ok");
}
