#include <rex/ppc/hook.h>
#include <rex/setting.h>
#include <rex/types.h>

#include <bit>
#include <cstdint>
#include <mutex>
#include <unordered_map>

#include "renut_engine/app/renut_logging.h"
#include "renut_engine/app/renut_settings.h"
#include "renut_engine/game/frame_rate.h"
#include "renut_engine/game/guest_call.h"
#include "renut_engine/game/physics_timing.h"
#include "renut_engine/online/online.h"

namespace {

struct WalkUpSlopesSettings final : rex::SettingOwner {
  WalkUpSlopesSettings() : rex::SettingOwner(renut::settings::kScope) { renut::settings::Add(*this); }
  REX_SETTING(bool, walk_up_slopes, false,
              "On foot, Banjo walks up slopes of any steepness instead of sliding back down. "
              "Off in online multiplayer unless the host allows cheats.");
};
WalkUpSlopesSettings &g_walk_up_slopes = *new WalkUpSlopesSettings();  // never freed, registered by RenutApp::OnConfigure

}  // namespace

REX_EXTERN(__imp__sub_82227F18);
REX_IMPORT(__imp__sub_823CE4F8, UpdateSliding, void(u32));

namespace {

using renut::guest::Load32;
using renut::guest::Store32;

// The on-foot body (sub_82227F18's).
constexpr uint32_t kBodyBusy = 1840;    // nonzero: the update does nothing
constexpr uint32_t kBodyGround = 1784;  // the ground it stands on, 0 for none
constexpr uint32_t kBodySlideSet = 1844;
constexpr uint32_t kBodySlideTime = 1852;  // float seconds on steep ground
constexpr uint32_t kBodyEntity = 48;
constexpr uint32_t kBodyState = 280;     // pointer to the state bits; byte 7 & 0x80: on the ground
constexpr uint32_t kGroundContacts = 396;
constexpr uint32_t kEntityDelta = 2732;  // float, this frame's seconds
constexpr float kSlideAfter = 0.5f;      // the slide time stops here, and the slide starts

bool Enabled() {
  return g_walk_up_slopes.walk_up_slopes.Get() &&
         (!renut::online::InSession() || renut::online::SessionAllowsCheats());
}

float LoadFloat(const uint8_t *base, uint32_t va) { return std::bit_cast<float>(Load32(base, va)); }

// After the game's update, which added this frame to a slide time of 'before' if the ground is steep:
// counts the frame as SteepTouch does instead.
void CountSteepGround(PPCContext &ctx, uint8_t *base, uint32_t body, float before) {
  static std::mutex mutex;
  static std::unordered_map<uint32_t, renut::physics::SteepTouch> touches;

  const float dt = LoadFloat(base, Load32(base, body + kBodyEntity) + kEntityDelta);
  const float after = LoadFloat(base, body + kBodySlideTime);
  const bool on_ground = (base[Load32(base, body + kBodyState) + 7] & 0x80) ||
                         Load32(base, Load32(base, body + kBodyGround) + kGroundContacts);
  float counted = after;
  {
    std::lock_guard lock(mutex);
    auto &touch = touches[body];
    if (touch.Update(on_ground, dt)) {
      if (touch.frames() && renut::physics::LogEnabled())
        RNUT_INFO("[ground] steep: body={:08X} frames={} time={:.3f} slide_time={:.3f}", body, touch.frames(),
                  touch.time(), after);
      touch = {};
    } else if (after > before) {
      counted = float(before + touch.Stand(dt));
    }
  }
  // At kSlideAfter the slide has started, and some states start it at once.
  if (after >= kSlideAfter || counted == after)
    return;
  Store32(base, body + kBodySlideTime, std::bit_cast<uint32_t>(counted < kSlideAfter ? counted : kSlideAfter));
  renut::guest::Guest g(ctx, base);
  UpdateSliding(g.ctx(), base, body);
}

}  // namespace

// void bodyGroundSlope(body*), once a frame for an on-foot body.
REX_HOOK_RAW(sub_82227F18) {
  const uint32_t body = ctx.r3.u32;
  if (!Enabled()) {
    const float before = LoadFloat(base, body + kBodySlideTime);
    __imp__sub_82227F18(ctx, base);
    if (!Load32(base, body + kBodyBusy) && Load32(base, body + kBodyGround))
      CountSteepGround(ctx, base, body, before);
    return;
  }
  if (Load32(base, body + kBodyBusy) || !Load32(base, body + kBodyGround))
    return;
  Store32(base, body + kBodySlideTime, 0);  // 0.0f
  renut::guest::Guest g(ctx, base);
  UpdateSliding(g.ctx(), base, body);
  Store32(base, body + kBodySlideSet, 0);
}
