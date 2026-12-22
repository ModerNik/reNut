#include <rex/ppc/hook.h>
#include <rex/setting.h>
#include <rex/types.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

#include "renut_engine/app/renut_settings.h"
#include "renut_engine/game/part_api.h"

REX_EXTERN(__imp__sub_82BC3F98);
REX_EXTERN(__imp__sub_8238D650);
REX_EXTERN(__imp__sub_8238D8C8);

namespace {

struct LodSettings final : rex::SettingOwner {
  LodSettings() : rex::SettingOwner(renut::settings::kScope) { renut::settings::Add(*this); }
  REX_SETTING(std::string, renut_lod_distance, "2x",
              "How far models keep their detailed meshes: 1x is the game's, 2x and 4x "
              "switch to the simpler ones that many times farther away (less pop-in), Max "
              "always draws the most detailed.",
              rex::Allowed("1x", "2x", "4x", "Max"));
  REX_SETTING(std::string, renut_grass_distance, "2x",
              "How far the level's grass is drawn, and its density kept: 1x is the "
              "game's, 2x, 4x and 8x draw it that many times farther away (less pop-in, "
              "more grass to draw).",
              rex::Allowed("1x", "2x", "4x", "8x"));
};
LodSettings &g_lod = *new LodSettings();  // never freed, registered by RenutApp::OnConfigure

// Bind on first use, after settings registration. The render workers never
// need to lock the settings registry or copy strings for each tile or model.
double LodDistanceScale() {
  static std::atomic<double> scale;
  static const auto watch = g_lod.renut_lod_distance.Bind([](const std::string &value) {
    scale.store(value == "Max" ? 0.0 : value == "4x" ? 0.25 : value == "2x" ? 0.5 : 1.0,
                std::memory_order_relaxed);
  });
  return scale.load(std::memory_order_relaxed);
}

float GrassDistanceScale() {
  static std::atomic<float> scale;
  static const auto watch = g_lod.renut_grass_distance.Bind([](const std::string &value) {
    scale.store(value == "8x" ? 8.0f : value == "4x" ? 4.0f : value == "2x" ? 2.0f : 1.0f,
                std::memory_order_relaxed);
  });
  return scale.load(std::memory_order_relaxed);
}

// Grass tile: distance band start floats at +0xB0, their count at +0xD0.
constexpr uint32_t kTileBandStarts = 0xB0;
constexpr uint32_t kTileBandCount = 0xD0;
constexpr uint32_t kMaxBands = (kTileBandCount - kTileBandStarts) / 4;

uint32_t LoadU32(const uint8_t *base, uint32_t va) {
  return rex::byte_swap(*reinterpret_cast<const uint32_t *>(base + va));
}

void StoreU32(uint8_t *base, uint32_t va, uint32_t value) {
  *reinterpret_cast<uint32_t *>(base + va) = rex::byte_swap(value);
}

// Scales a grass tile's band starts while it lives, then puts the game's back.
class ScaledGrassBands {
 public:
  ScaledGrassBands(uint8_t *base, uint32_t tile) : base_(base), tile_(tile) {
    const float scale = GrassDistanceScale();
    count_ = LoadU32(base, tile + kTileBandCount);
    if (scale == 1.0f || count_ < 2 || count_ > kMaxBands) {
      count_ = 0;
      return;
    }
    for (uint32_t i = 0; i < count_; ++i) {
      const uint32_t va = tile + kTileBandStarts + 4 * i;
      saved_[i] = LoadU32(base, va);
      float start;
      std::memcpy(&start, &saved_[i], sizeof(start));
      start *= scale;
      uint32_t bits;
      std::memcpy(&bits, &start, sizeof(bits));
      StoreU32(base, va, bits);
    }
  }

  ~ScaledGrassBands() {
    for (uint32_t i = 0; i < count_; ++i)
      StoreU32(base_, tile_ + kTileBandStarts + 4 * i, saved_[i]);
  }

 private:
  uint8_t *base_;
  uint32_t tile_;
  uint32_t count_ = 0;
  uint32_t saved_[kMaxBands] = {};
};

} // namespace

// BOOL sub_82BC3F98(model, instance, view, ..., double distance_scale, double bias). NutTool's shown model keeps
// its top detail level, as "Max" does: a player model's lower levels can lack parts (its mouth).
REX_HOOK_RAW(sub_82BC3F98) {
  ctx.f1.f64 *= renut::game::part_api::ShownRenderInstance(ctx.r4.u32) ? 0.0 : LodDistanceScale();
  __imp__sub_82BC3F98(ctx, base);
}

// void sub_8238D650(tile, view, ...; v1 = camera position): the patch bands
REX_HOOK_RAW(sub_8238D650) {
  ScaledGrassBands scaled(base, ctx.r3.u32);
  __imp__sub_8238D650(ctx, base);
}

// void sub_8238D8C8(tile, frustum; v1 = camera position): patch visibility
REX_HOOK_RAW(sub_8238D8C8) {
  ScaledGrassBands scaled(base, ctx.r3.u32);
  __imp__sub_8238D8C8(ctx, base);
}
