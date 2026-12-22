// The camera turns only when the player turns it: no swinging back behind Banjo or the vehicle.

#include <rex/ppc/hook.h>
#include <rex/setting.h>
#include <rex/types.h>
#include <rex/utility.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>

#include "renut_engine/app/renut_settings.h"

REX_EXTERN(__imp__sub_822C57D8);  // the gameplay camera's yaw
REX_EXTERN(__imp__sub_822C6138);  // the gameplay camera's pitch
REX_EXTERN(__imp__sub_8223DD20);  // advance a smoothed value

namespace {

struct FreeCameraSettings final : rex::SettingOwner {
  FreeCameraSettings() : rex::SettingOwner(renut::settings::kScope) { renut::settings::Add(*this); }
  REX_SETTING(bool, renut_free_camera, false,
              "Look up, down and around without the camera centering itself behind Banjo or a "
              "vehicle. Walls and cutscenes still move it.");
};
FreeCameraSettings &g_free = *new FreeCameraSettings();  // never freed, registered by RenutApp::OnConfigure

// Guest data: the camera's pointer table (argument 1 of both hooks).
constexpr uint32_t kTableParams = 32;  // the camera mode's parameters
constexpr uint32_t kTableState = 64;   // its running state
// The pitch smoother lives in each camera, including in split screen.
constexpr uint32_t kTableSmoothers = 48;
constexpr uint32_t kTableResetFlags = 60;
constexpr uint32_t kResetPitch = 12;
constexpr uint32_t kPitchSmoother = 240;
constexpr uint32_t kLowerLimit = 28;
constexpr uint32_t kUpperLimit = 32;
constexpr float kPitchLimit = 1.55f;  // radians, just short of the poles
constexpr float kPitchSpeed = 2.0f;   // radians per second at full stick

struct PitchUpdate {
  uint32_t smoother;
  float target;
};
thread_local PitchUpdate t_pitch{};

// Parameters.
constexpr uint32_t kAlignYawRate = 60;      // f32: turning to the player's facing
constexpr uint32_t kLookAheadRate = 64;     // f32: looking where the player moves
constexpr uint32_t kFollowYawLimit = 76;    // f32: turning behind the player's movement, at most
// State.
constexpr uint32_t kRecenterTime = 76;      // f32: what is left of the turn some modes start with

uint32_t Load32(const uint8_t *base, uint32_t va) {
  uint32_t v;
  std::memcpy(&v, base + va, 4);
  return rex::byte_swap(v);
}

void Store32(uint8_t *base, uint32_t va, uint32_t v) {
  v = rex::byte_swap(v);
  std::memcpy(base + va, &v, 4);
}

// Clears bits of a guest word until the end of the scope.
class Cleared {
public:
  Cleared(uint8_t *base, uint32_t va, uint32_t mask = 0xFFFFFFFF) : base_(base), va_(va), old_(Load32(base, va)) {
    Store32(base, va, old_ & ~mask);
  }
  ~Cleared() { Store32(base_, va_, old_); }
  Cleared(const Cleared &) = delete;
  Cleared &operator=(const Cleared &) = delete;

private:
  uint8_t *base_;
  uint32_t va_, old_;
};

} // namespace

// void sub_822C57D8(table, double stick, double dt)
REX_HOOK_RAW(sub_822C57D8) {
  if (!g_free.renut_free_camera.Get()) {
    __imp__sub_822C57D8(ctx, base);
    return;
  }
  const uint32_t params = Load32(base, ctx.r3.u32 + kTableParams);
  Store32(base, Load32(base, ctx.r3.u32 + kTableState) + kRecenterTime, 0);
  const Cleared align(base, params + kAlignYawRate);
  const Cleared look_ahead(base, params + kLookAheadRate);
  const Cleared follow(base, params + kFollowYawLimit);
  __imp__sub_822C57D8(ctx, base);
}

// void sub_822C6138(table, double stick, double dt)
REX_HOOK_RAW(sub_822C6138) {
  // Let the game seed both the current angle and target on a camera reset.
  if (!g_free.renut_free_camera.Get() || Load32(base, Load32(base, ctx.r3.u32 + kTableResetFlags) + kResetPitch)) {
    __imp__sub_822C6138(ctx, base);
    return;
  }

  // The game rebuilds the target from the mode's pitch plus a stick offset
  // every frame. Integrate input into the previous target before it is lost.
  const uint32_t smoother = Load32(base, ctx.r3.u32 + kTableSmoothers) + kPitchSmoother;
  const float previous = std::bit_cast<float>(Load32(base, smoother));
  const float delta = static_cast<float>(ctx.f1.f64 * ctx.f2.f64 * kPitchSpeed);
  const PitchUpdate saved = t_pitch;
  t_pitch = {smoother, std::clamp(previous + delta, -kPitchLimit, kPitchLimit)};
  __imp__sub_822C6138(ctx, base);
  t_pitch = saved;
}

// sub_822C6138 sets the mode limits immediately before advancing the smoother.
// Override only this camera's pitch, leaving smoothing and view updates intact.
REX_HOOK_RAW(sub_8223DD20) {
  const uint32_t smoother = ctx.r3.u32;
  if (t_pitch.smoother && smoother == t_pitch.smoother) {
    Store32(base, smoother, std::bit_cast<uint32_t>(t_pitch.target));
    Store32(base, smoother + kLowerLimit, std::bit_cast<uint32_t>(-kPitchLimit));
    Store32(base, smoother + kUpperLimit, std::bit_cast<uint32_t>(kPitchLimit));
  }
  __imp__sub_8223DD20(ctx, base);
}
