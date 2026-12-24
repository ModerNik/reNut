#if defined(_WIN32)
#include <windows.h>
#else
#include <SDL3/SDL_video.h>
#endif

#include <rex/ppc/hook.h>
#include <rex/setting.h>
#include <rex/settings_registry.h>
#include <rex/types.h>
#include <rexfabric/project_hooks.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

#include "renut_engine/app/renut_logging.h"
#include "renut_engine/app/renut_settings.h"
#include "renut_engine/game/arcade_api.h"
#include "renut_engine/game/custom_npcs.h"
#include "renut_engine/game/editor_stick.h"
#include "renut_engine/game/guest_call.h"
#include "renut_engine/game/part_api.h"
#include "renut_engine/game/physics_timing.h"
#include "renut_engine/game/stereo.h"
#include "renut_engine/game/throttle_smoothing.h"
#include "renut_engine/ui/position_overlay.h"
#include "nuttool/session.h"

namespace {

struct FrameSettings final : rex::SettingOwner {
	FrameSettings() : rex::SettingOwner(renut::settings::kScope) { renut::settings::Add(*this); }
	REX_SETTING(bool, debug_player_position, false,
		"Shows Banjo's position (x, y, z) in the top right: the coordinates world doors, characters and "
		"markers take.");
	REX_SETTING(bool, renut_physics_whole_steps, true,
		"Advance physics by whole steps each frame. Off: the game's own stepping, which "
		"flings Banjo about on ledges and ladders at 60 fps and above.");
	REX_SETTING(bool, renut_physics_substeps, true,
		"Above 60 fps, shorten the physics step to a frame's length so every frame "
		"advances physics by one step. Needs renut_physics_whole_steps.");
	REX_SETTING(bool, renut_physics_game_delta, false,
		"Experimental: size physics steps from game time instead of the smoothed frame rate. "
		"Requires whole steps and substeps. Disable to restore the original scheduler.");
	REX_SETTING(bool, renut_physics_log, false,
		"Log physics calls, skipped advances and requested vs. submitted time once per second. Also logs "
		"characters that keep losing the ground, what each slide started on, and each time on steep ground.");
	REX_SETTING(std::string, frame_cap, "60",
		"Frame-rate cap (low-overhead limiter that cuts GPU load). "
		"Off = uncapped, Display = match monitor refresh. With renut_vsync on, the "
		"display paces the game at its refresh, and only caps below it apply.",
		rex::Allowed("Off", "30", "60", "120", "144", "240", "Display"));
};
FrameSettings &g_frame = *new FrameSettings();  // never freed, registered by RenutApp::OnConfigure

}  // namespace

namespace renut::debug {

// debug_player_position, for the position overlay (ui/position_overlay.h).
bool PlayerPositionEnabled() {
	return g_frame.debug_player_position.Get();
}

}  // namespace renut::debug

bool renut::physics::LogEnabled() {
	return g_frame.renut_physics_log.Get();
}

// Typed import of the original generated implementation at sub_823BBE58.
REX_IMPORT(__imp__rex_setParamInterval, SetParamInterval, void(int));

// Klungo's arcade games run their logic once per frame, so while the arcade
// exists the frame limiter holds the game at 30 fps at most.
static constexpr int kKlungoArcadeFps = 30;
static std::atomic<bool> g_klungoArcade{ false };

void klungoConstruct_hook() // Called at 8244a7a0 (End of the function)
{
	SetParamInterval(2);
	g_klungoArcade.store(true, std::memory_order_relaxed);
}

void klungoDestruct_hook() // Called at 8244b744 (End of the function)
{
	// Back to the game's own interval: everything in the game that changes it
	// (the movie player, the loading swap) restores 7 afterwards.
	SetParamInterval(7);
	g_klungoArcade.store(false, std::memory_order_relaxed);
}

// Klungo's arcade 2 (the DLC; built by sub_823C47E0, torn down by
// sub_823C68A8), held at 30 fps the same way.
void klungoDlcConstruct_hook() // Called at 823c519c (End of the function)
{
	klungoConstruct_hook();
}

void klungoDlcDestruct_hook() // Called at 823c6b80 (End of the function)
{
	klungoDestruct_hook();
}

// The Saucer of Peril Returns never ends above 30 fps (the ride stops short of
// its last gate), so it is held at 30 fps; challengeMan + 12 is the running id.
static constexpr uint32_t kSaucerOfPerilChallenge = 0x3DDFA82A;  // aid_challenge_banjox_terrorium_act2_game3
static constexpr uint32_t kChallengeIdOffset = 12;
// challengeMan + 20: its state (challengeManSetState); 6 to 17 is the
// challenge in play.
static constexpr uint32_t kChallengeStateOffset = 20;
static constexpr int32_t kChallengePlayFirst = 6;
static constexpr int32_t kChallengePlayEnd = 18;
static std::atomic<bool> g_saucerOfPeril{ false };

REXFABRIC_HOOKABLE(sub_821BD590);  // mods' rex.hook on the tick run around the game's own
REX_EXTERN(__imp__sub_824FF2F0);

REX_EXTERN(__imp__sub_821CD438);

// An avatar's position (entity + 80, as the camera reads it).
static constexpr uint32_t kAvatarPosition = 80;

// void sub_821CD438(player, , avatar, world): the player's camera, each frame, on foot or driving
// (Showdown Town included); it aims at the avatar's position. The position overlay reads Banjo's here.
REX_HOOK_RAW(sub_821CD438)
{
	const uint32_t avatar = ctx.r5.u32;
	renut::game::custom_npcs::SetPlayerAvatar(avatar);  // renut.player
	if (avatar && g_frame.debug_player_position.Get()) {
		auto loadf = [&](uint32_t va) {
			const uint32_t bits = rex::byte_swap(*reinterpret_cast<const uint32_t*>(base + va));
			float f;
			std::memcpy(&f, &bits, 4);
			return f;
		};
		renut::debug::PlayerPosition &p = renut::debug::g_player_position;
		p.x.store(loadf(avatar + kAvatarPosition), std::memory_order_relaxed);
		p.y.store(loadf(avatar + kAvatarPosition + 4), std::memory_order_relaxed);
		p.z.store(loadf(avatar + kAvatarPosition + 8), std::memory_order_relaxed);
		p.known.store(true, std::memory_order_release);
	}
	__imp__sub_821CD438(ctx, base);
}

// void challengeManTick(challengeMan*), once a frame from sub_82207320. The
// running challenge also picks reNut's challenge songs (stereo.h).
REX_HOOK_RAW(sub_821BD590)
{
	const uint32_t man = ctx.r3.u32;
	REXFABRIC_ORIGINAL(sub_821BD590)(ctx, base);
	const uint32_t id = rex::byte_swap(*reinterpret_cast<const uint32_t*>(base + man + kChallengeIdOffset));
	g_saucerOfPeril.store(id == kSaucerOfPerilChallenge, std::memory_order_relaxed);
	const int32_t state = int32_t(rex::byte_swap(*reinterpret_cast<const uint32_t*>(base + man + kChallengeStateOffset)));
	renut::game::ChallengeMusicTick(ctx, base, id, state >= kChallengePlayFirst && state < kChallengePlayEnd);
	renut::game::WorldMusicTick(ctx, base, renut::game::custom_npcs::ActiveScene());
	renut::game::NpcSoundsTick(ctx, base, renut::game::custom_npcs::ActiveScene());
	renut::game::part_api::GameTick(ctx, base);  // renut.game_tick, and the mods' calls waiting for it
	renut::nuttool::StudioTick(ctx, base);       // the in-game NutTool's work on the game's thread
}

// void challengeManTeardown(challengeMan*, bool). The tick may stop with the
// id still set (leaving the world), so the hold and the song end here too.
REX_HOOK_RAW(sub_824FF2F0)
{
	__imp__sub_824FF2F0(ctx, base);
	g_saucerOfPeril.store(false, std::memory_order_relaxed);
	renut::debug::g_player_position.known.store(false, std::memory_order_release);
	renut::game::custom_npcs::SetPlayerAvatar(0);
	renut::game::ChallengeMusicTick(ctx, base, 0, false);
}

REX_EXTERN(__imp__sub_82353060);

// These are inputs to Havok. Only the original guest code knows how many steps actually ran.
static void LogPhysics(double interval, double delta, renut::physics::Advance advance, bool direct)
{
	struct Sample {
		double elapsed = 0, requested = 0, submitted = 0;
		unsigned calls = 0, skipped = 0, multiple = 0;
		bool direct = false;
	};
	static Sample sample;
	if (!g_frame.renut_physics_log.Get()) {
		if (sample.calls) sample = {};
		return;
	}
	if (sample.direct != direct || interval >= 1.0)
		sample = {};
	sample.direct = direct;
	if (sample.calls) sample.elapsed += interval;
	++sample.calls;
	sample.skipped += delta > 0 && advance.delta == 0;
	sample.multiple += advance.delta > 1.5 * advance.step;
	sample.requested += delta;
	sample.submitted += advance.delta;
	if (sample.elapsed >= 1.0) {
		RNUT_INFO("[physics] game_delta={} calls={} skipped={} multi={} requested={:.3f}ms submitted={:.3f}ms",
			direct, sample.calls, sample.skipped, sample.multiple, sample.requested * 1000, sample.submitted * 1000);
		sample = {};
	}
}

// void physicsStep(float frameDelta, float step), called only on the physics thread.
REX_HOOK_RAW(sub_82353060)
{
	using clock = std::chrono::steady_clock;
	static clock::time_point last{};
	static renut::physics::Timing timing;
	const auto now = clock::now();
	const double interval = last == clock::time_point{} ? 0.0 : std::chrono::duration<double>(now - last).count();
	last = now;

	const bool whole = g_frame.renut_physics_whole_steps.Get();
	const bool substeps = g_frame.renut_physics_substeps.Get();
	const bool direct = g_frame.renut_physics_game_delta.Get();
	const auto advance = timing.Schedule(ctx.f1.f64, ctx.f2.f64, interval, whole, substeps, direct);
	LogPhysics(interval, ctx.f1.f64, advance, whole && substeps && direct && float(ctx.f2.f64) == renut::physics::kStep);
	ctx.f1.f64 = advance.delta;
	ctx.f2.f64 = advance.step;
	__imp__sub_82353060(ctx, base);
}

REX_EXTERN(__imp__sub_8222F088);

namespace {

// A character's ground controller (sub_8222F088's).
constexpr uint32_t kGroundBody = 0;
constexpr uint32_t kGroundFlags = 12;      // 2: falls by height, 4: has the ground cast
constexpr uint32_t kGroundCastHit = 210;   // u8
constexpr uint32_t kGroundNormal = 320;    // averaged over the frame's contacts
constexpr uint32_t kGroundContacts = 396;
// Its body.
constexpr uint32_t kBodyState = 280;       // pointer to the state bits; byte 7 & 0x80: on the ground
constexpr uint32_t kBodyHitNormal = 336;
constexpr uint32_t kBodyHasGround = 354;   // u8
constexpr uint32_t kBodySurface = 356;
constexpr uint32_t kBodyMode = 1668;
constexpr uint32_t kBodySlideTime = 1852;  // float seconds; it slides from 0.5

// Switches of the on-ground bit in a second that jumping and walking don't reach.
constexpr unsigned kGroundFlicker = 8;

float LoadFloat(const uint8_t *base, uint32_t va)
{
	return std::bit_cast<float>(renut::guest::Load32(base, va));
}

struct GroundSample {
	std::chrono::steady_clock::time_point start{};
	unsigned frames = 0, no_contact = 0, no_ground = 0, flips = 0;
	bool grounded = false, sliding = false;
};

// Before the update, the ground is still what the last sub_82227F18 (the slope check) read.
void LogSlide(GroundSample &sample, const uint8_t *base, uint32_t ground, uint32_t body)
{
	using renut::guest::Load32;
	const float time = LoadFloat(base, body + kBodySlideTime);
	const bool sliding = time >= 0.5f;
	if (sliding && !sample.sliding) {
		const uint32_t state = Load32(base, body + kBodyState);
		RNUT_INFO("[ground] slide: body={:08X} mode={} time={:.3f} contacts={} normal_y={:.3f} hit_normal_y={:.3f} "
			"surface={:08X} state={:08X}{:08X}{:08X}{:08X}",
			body, Load32(base, body + kBodyMode), time, Load32(base, ground + kGroundContacts),
			LoadFloat(base, ground + kGroundNormal + 4), LoadFloat(base, body + kBodyHitNormal + 4),
			Load32(base, body + kBodySurface), Load32(base, state), Load32(base, state + 4),
			Load32(base, state + 8), Load32(base, state + 12));
	}
	sample.sliding = sliding;
}

void LogFlicker(GroundSample &sample, const uint8_t *base, uint32_t ground, uint32_t body,
	std::chrono::steady_clock::time_point now)
{
	using renut::guest::Load32;
	const bool grounded = base[Load32(base, body + kBodyState) + 7] & 0x80;
	sample.flips += sample.frames && grounded != sample.grounded;
	sample.grounded = grounded;
	++sample.frames;
	sample.no_contact += Load32(base, ground + kGroundContacts) == 0;
	sample.no_ground += base[body + kBodyHasGround] == 0;
	if (now - sample.start < std::chrono::seconds(1))
		return;
	if (sample.flips >= kGroundFlicker) {
		RNUT_INFO("[ground] flicker: body={:08X} mode={} flags={:X} flips={} frames={} no_contact={} no_ground={} cast_hit={}",
			body, Load32(base, body + kBodyMode), Load32(base, ground + kGroundFlags), sample.flips, sample.frames,
			sample.no_contact, sample.no_ground, base[ground + kGroundCastHit]);
	}
	sample = {.start = now, .grounded = grounded, .sliding = sample.sliding};
}

}  // namespace

// void characterGroundUpdate(ground controller*), once a frame for each character: turns the frame's contacts
// into the ground it stands on.
REX_HOOK_RAW(sub_8222F088)
{
	if (!g_frame.renut_physics_log.Get()) {
		__imp__sub_8222F088(ctx, base);
		return;
	}
	static std::mutex mutex;
	static std::unordered_map<uint32_t, GroundSample> samples;
	const uint32_t ground = ctx.r3.u32;
	const uint32_t body = renut::guest::Load32(base, ground + kGroundBody);
	const auto now = std::chrono::steady_clock::now();
	{
		std::lock_guard lock(mutex);
		LogSlide(samples[body], base, ground, body);
	}
	__imp__sub_8222F088(ctx, base);
	std::lock_guard lock(mutex);
	LogFlicker(samples[body], base, ground, body, now);
}

static uint32_t renutLoadU32(const uint8_t* base, uint32_t va)
{
	return rex::byte_swap(*reinterpret_cast<const uint32_t*>(base + va));
}

static float renutLoadFloat(const uint8_t* base, uint32_t va)
{
	const uint32_t bits = renutLoadU32(base, va);
	float f;
	std::memcpy(&f, &bits, sizeof(f));
	return f;
}

static void renutStoreFloat(uint8_t* base, uint32_t va, float f)
{
	uint32_t bits;
	std::memcpy(&bits, &f, sizeof(bits));
	*reinterpret_cast<uint32_t*>(base + va) = rex::byte_swap(bits);
}

// Both throttle hooks below undo the game's zeroing of a small throttle, which at high
// frame rates keeps a vehicle from starting (throttle_smoothing.h).
static constexpr uint32_t kControllerVehicle = 4;
static constexpr uint32_t kControllerWeight = 8;  // 0: not in use, its throttle is 0
static constexpr uint32_t kFlightThrottle = 668, kFlightTrigger = 672;
static constexpr uint32_t kGroundThrottle = 212;

REX_EXTERN(__imp__sub_822562D0);
REX_EXTERN(__imp__sub_821D1FC0);
REX_EXTERN(__imp__sub_825DC468);  // float trigger(vehicle, device, 1 accelerate / 0 brake)

// void flightControllerInput(controller, float dt)
REX_HOOK_RAW(sub_822562D0)
{
	const uint32_t controller = ctx.r3.u32;
	const double dt = ctx.f1.f64;
	const float before = renutLoadFloat(base, controller + kFlightThrottle);
	__imp__sub_822562D0(ctx, base);
	if (renutLoadFloat(base, controller + kFlightThrottle) != 0.0f ||
		renutLoadFloat(base, controller + kControllerWeight) == 0.0f)
		return;
	const float trigger = renutLoadFloat(base, controller + kFlightTrigger);
	renutStoreFloat(base, controller + kFlightThrottle, float(renut::physics::KeepThrottle(before, trigger, dt)));
}

// void groundControllerThrottle(controller, device, float dt)
REX_HOOK_RAW(sub_821D1FC0)
{
	const uint32_t controller = ctx.r3.u32, device = ctx.r4.u32;
	const double dt = ctx.f1.f64;
	const float before = renutLoadFloat(base, controller + kGroundThrottle);
	__imp__sub_821D1FC0(ctx, base);
	if (!device || renutLoadFloat(base, controller + kGroundThrottle) != 0.0f)
		return;
	auto trigger = [&](uint32_t which) {
		ctx.r3.u64 = renutLoadU32(base, controller + kControllerVehicle);
		ctx.r4.u64 = device;
		ctx.r5.u64 = which;
		__imp__sub_825DC468(ctx, base);
		return ctx.f1.f64;
	};
	const double accelerate = trigger(1);
	const double target = renut::physics::GroundTarget(before, accelerate - trigger(0));
	renutStoreFloat(base, controller + kGroundThrottle, float(renut::physics::KeepThrottle(before, target, dt)));
}

// Vehicle steering (calcSteering sub_8233FA80) can leave a centred wheel's angle
// just under 2pi (full lock); wraps the angles back to [-pi, pi).

static constexpr uint32_t kSteeringWheelCountOffset = 12;  // steering + 12: wheel count
static constexpr uint32_t kSteeringOutWheelsOffset = 4;    // out + 4: wheel angles

REX_EXTERN(__imp__sub_8233FA80);

// void calcSteering(this, float dt, vehicle, driverInput, SteeringAnglesOutput* out)
REX_HOOK_RAW(sub_8233FA80)
{
	const uint32_t steering = ctx.r3.u32;
	const uint32_t out = ctx.r7.u32;
	__imp__sub_8233FA80(ctx, base);
	if (!steering || !out)
		return;
	const int32_t count = int32_t(renutLoadU32(base, steering + kSteeringWheelCountOffset));
	const uint32_t wheels = renutLoadU32(base, out + kSteeringOutWheelsOffset);
	if (!wheels || count <= 0 || count > 64)
		return;
	constexpr float kPi = 3.14159265f;
	constexpr float kTwoPi = 6.28318531f;
	for (int32_t i = 0; i < count; ++i) {
		uint32_t* slot = reinterpret_cast<uint32_t*>(base + wheels + 4 * uint32_t(i));
		const uint32_t raw = rex::byte_swap(*slot);
		float angle;
		std::memcpy(&angle, &raw, sizeof(angle));
		if (!(angle >= kPi || angle < -kPi))
			continue;
		angle = angle >= kPi ? angle - kTwoPi : angle + kTwoPi;
		uint32_t fixed;
		std::memcpy(&fixed, &angle, sizeof(fixed));
		*slot = rex::byte_swap(fixed);
	}
}

REX_EXTERN(__imp__sub_821B7120);

// void vehicleEditorTick(editor, float dt, pad, camera), once a frame for each editor. Its left stick moves
// the cursor or the held part (sub_8262CBE8) and is remembered for the next frame, so the whole tick
// gets the stick without the spring back of a release (editor_stick.h).
REX_HOOK_RAW(sub_821B7120)
{
	struct Stick { renut::game::EditorStickAxis x, y; };
	static std::unordered_map<uint32_t, Stick> sticks;  // by editor
	const uint32_t pad = ctx.r4.u32;
	if (!pad) {
		__imp__sub_821B7120(ctx, base);
		return;
	}
	// pad + 16: the pad's record, its current entry's index then the 40-byte entries.
	const uint32_t x_va = pad + 16 + renut::guest::Load32(base, pad + 16) * 40 + 20, y_va = x_va + 4;
	const uint32_t x = renut::guest::Load32(base, x_va), y = renut::guest::Load32(base, y_va);
	const double dt = ctx.f1.f64;
	Stick& stick = sticks[ctx.r3.u32];
	renut::guest::Store32(base, x_va, std::bit_cast<uint32_t>(stick.x.Filter(std::bit_cast<float>(x), dt)));
	renut::guest::Store32(base, y_va, std::bit_cast<uint32_t>(stick.y.Filter(std::bit_cast<float>(y), dt)));
	__imp__sub_821B7120(ctx, base);
	renut::guest::Store32(base, x_va, x);
	renut::guest::Store32(base, y_va, y);
}

// renut_vsync (gpu/backend/present.cpp), found once it is registered; its default (on) until then.
static bool renutVsync()
{
	static std::atomic<rex::Setting<bool>*> vsync{ nullptr };
	rex::Setting<bool>* setting = vsync.load(std::memory_order_acquire);
	if (!setting) {
		auto found = REX_SETTINGS().Find("renut.renut_vsync");
		if (!found || (*found)->GetType() != rex::SettingType::kBool)
			return true;
		setting = static_cast<rex::Setting<bool>*>(*found);
		vsync.store(setting, std::memory_order_release);
	}
	return setting->Get();
}


#if defined(_WIN32)

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

static HANDLE renutFrameTimer()
{
	static HANDLE timer = []() -> HANDLE {
		HANDLE h = CreateWaitableTimerExW(nullptr, nullptr,
			CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
		if (!h) h = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
		return h;
	}();
	return timer;
}

// The primary display's refresh rate, or 0 if unknown.
static int renutDisplayHz()
{
	DEVMODEW dm{}; dm.dmSize = sizeof(dm);
	if (EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1)
		return static_cast<int>(dm.dmDisplayFrequency);
	return 0;
}

// Sleeps about 'duration' (the limiter spins the rest).
static void renutSleep(std::chrono::steady_clock::duration duration)
{
	if (HANDLE timer = renutFrameTimer()) {
		LARGE_INTEGER due;
		due.QuadPart = -static_cast<LONGLONG>(
			std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count() / 100);
		if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) {
			WaitForSingleObject(timer, INFINITE);
			return;
		}
	}
	std::this_thread::sleep_for(duration);
}

#else

// The primary display's refresh rate, or 0 if unknown (before SDL's video
// subsystem is up, for one).
static int renutDisplayHz()
{
	const SDL_DisplayID display = SDL_GetPrimaryDisplay();
	const SDL_DisplayMode* mode = display ? SDL_GetCurrentDisplayMode(display) : nullptr;
	return mode && mode->refresh_rate > 1.0f ? static_cast<int>(mode->refresh_rate + 0.5f) : 0;
}

// Linux sleeps (nanosleep) are fine-grained already.
static void renutSleep(std::chrono::steady_clock::duration duration)
{
	std::this_thread::sleep_for(duration);
}

#endif

// The user's frame_cap setting; 0 = uncapped.
static int renutUserFrameCapFps()
{
	const std::string v = g_frame.frame_cap.Get();
	if (v.empty() || v == "Off") return 0;
	// Asked once it is known.
	static int hz = 0;
	if (!hz) hz = renutDisplayHz();
	// With vsync the display paces the game, so a cap at or above the refresh
	// is dropped (it would drift against vblank).
	const bool vsync = renutVsync();
	if (v == "Display")
		return vsync ? 0 : (hz ? hz : 60);
	const int fps = std::atoi(v.c_str());
	return vsync && hz && fps >= hz ? 0 : fps;
}

// What the limiter holds the game to: the user's cap, lowered to 30 fps in
// Klungo's arcade (unless a mod runs it at full speed) and The Saucer of Peril Returns.
static int renutFrameCapFps()
{
	const int fps = renutUserFrameCapFps();
	const bool arcade = g_klungoArcade.load(std::memory_order_relaxed) &&
		!renut::game::arcade_api::FullSpeed();
	if (!arcade && !g_saucerOfPeril.load(std::memory_order_relaxed))
		return fps;
	return fps > 0 ? std::min(fps, kKlungoArcadeFps) : kKlungoArcadeFps;
}

void renutFrameLimit()
{
	using clock = std::chrono::steady_clock;
	static clock::time_point next = clock::now();

	const int fps = renutFrameCapFps();
	if (fps <= 0) {
		next = clock::now(); 
		return;
	}

	const auto frameDur = std::chrono::duration_cast<clock::duration>(
		std::chrono::duration<double>(1.0 / fps));
	next += frameDur;

	clock::time_point now = clock::now();
	if (next <= now) {
		next = now;
		return;
	}

	constexpr auto kSpinTail = std::chrono::microseconds(400);
	for (;;) {
		now = clock::now();
		if (now >= next) break;
		const auto remaining = next - now;
		if (remaining > kSpinTail) {
			renutSleep(remaining - kSpinTail);
		} else {
			std::this_thread::yield();  
		}
	}
}
