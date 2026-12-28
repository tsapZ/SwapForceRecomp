// The free camera's place in this game (skylanders-portal portal_rex/free_camera.h; Core of Light #328).
//
// The camera: the renderer (sub_82B992A8, the scene's igRenderCamera, once a frame) asks the game's camera for its angle
// across (sub_82A04CE8, first; radians in f1), its view (sub_82A02168: r3 where to, r4 the camera), its forward
// (sub_82A00530) and its up (sub_82A004D8; r3 where to). The game's own code asks the same functions (where "up" on the
// stick goes, among others), so the camera of the player's own is given only while the renderer asks.
//
// The player: CPlayerJumpComponent's check in where_hook.cpp, once a frame for every player, tells the place at the feet.
//
// The ray: sub_82F207B8 is the game's cast through Havok's world: r3 where the answer goes (a byte: hit), r4 an object with
// the world at +4 and a slope limit at +8, r5 from, r6 to, r7 the filter, r8 where the share of the way goes, r9 the
// normal; in metres, 0.0254 to a game unit. The world is at +20 of the object at 0x832B0C78.
//
// The pad: sub_82F47D78 is XInputGetState (r3 the player, r4 the X_INPUT_STATE).

#include "hooks/free_camera_hook.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/hook.h>

#include "game/magic_moment_watch.h"
#include "portal_rex/free_camera.h"
#include "portal_rex/free_camera_guest.h"

namespace camera = skylanders::free_camera;

extern "C" void __imp__sub_82A02168(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82F207B8(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82F47D78(PPCContext& __restrict ctx, uint8_t* base);

namespace {

constexpr float kUnit = 70.0f, kMetres = 0.0254f;
constexpr camera::Space kSpace{false, true, kUnit};
constexpr uint32_t kFilter = 0xC1000004;  // the one the game asks for the ground under a Skylander's feet with
constexpr uint32_t kWorld = 0x832B0C78 + 20;

using Clock = std::chrono::steady_clock;

thread_local bool t_rendering = false;  // inside the renderer's set-up of the scene's camera
bool g_have = false;                    // the camera of the player's own for this set-up; the renderer's thread only
camera::View g_mine;
bool g_have_player = false;
camera::Vec3 g_player;
Clock::time_point g_player_at;

camera::RayHit Cast(PPCContext& ctx, uint8_t* base, const camera::Vec3& from, const camera::Vec3& to) {
  camera::RayHit hit;
  const uint32_t world = camera::Load32(base, kWorld);
  if (!camera::Readable(world, 0x80)) return hit;
  camera::GuestCall<0x60> call(ctx, base);
  const uint32_t at = call.scratch();
  const float k = kUnit * kMetres;
  camera::StoreVec4(base, at, {from.x * k, from.y * k, from.z * k}, 0);
  camera::StoreVec4(base, at + 0x10, {to.x * k, to.y * k, to.z * k}, 0);
  camera::Store32(base, at + 0x34, world);
  ctx.r3.u64 = at + 0x40;
  ctx.r4.u64 = at + 0x30;
  ctx.r5.u64 = at;
  ctx.r6.u64 = at + 0x10;
  ctx.r7.u64 = kFilter;
  ctx.r8.u64 = at + 0x44;
  ctx.r9.u64 = at + 0x20;
  __imp__sub_82F207B8(ctx, base);
  if (!base[at + 0x40]) return hit;
  const float share = camera::LoadFloat(base, at + 0x44);
  if (!(share >= 0 && share <= 1)) return hit;
  hit.hit = true;
  hit.point = {from.x + (to.x - from.x) * share, from.y + (to.y - from.y) * share, from.z + (to.z - from.z) * share};
  hit.normal = camera::LoadVec3(base, at + 0x20);
  return hit;
}

}  // namespace

namespace swapforcerecomp {

void NoteCameraPlayer(float x, float y, float z) {
  g_player = kSpace.ToWorld({x, y, z});
  g_player_at = Clock::now();
  g_have_player = true;
}

}  // namespace swapforcerecomp

namespace {
void StoreAxis(uint8_t* base, uint32_t out, const camera::Vec3& v) {
  camera::StoreFloat(base, out, v.x), camera::StoreFloat(base, out + 4, v.y), camera::StoreFloat(base, out + 8, v.z);
}
}  // namespace

namespace swapforcerecomp {

void BeginFreeCamera() {
  g_have = false;
  t_rendering = true;
}

void EndFreeCamera() { t_rendering = false; }

// The renderer's first question, so the frame's camera is worked out here.
void FreeCameraAcross(PPCContext& ctx, uint8_t* base, uint32_t place) {
  if (!t_rendering || !camera::Wanted()) return;
  const float across = float(ctx.f1.f64);
  if (!g_have) {
    camera::Frame frame;
    {
      camera::GuestCall<0x40> call(ctx, base);
      ctx.r3.u64 = call.scratch();
      ctx.r4.u64 = place;
      __imp__sub_82A02168(ctx, base);
      frame.game = camera::CameraOf(camera::LoadMatrix(base, call.scratch()), kSpace);
    }
    frame.game.across = across / camera::kDegrees;
    frame.have_player = g_have_player && Clock::now() - g_player_at < std::chrono::milliseconds(300);
    frame.player = g_player;
    frame.held = swapforcerecomp::MagicMomentActive();
    frame.ray = [&](const camera::Vec3& from, const camera::Vec3& to) { return Cast(ctx, base, from, to); };
    g_have = camera::Update(frame, g_mine);
  }
  if (g_have) ctx.f1.f64 = double(g_mine.across * camera::kDegrees);
}

void FreeCameraView(uint8_t* base, uint32_t out) {
  if (t_rendering && g_have) camera::StoreMatrix(base, out, camera::ViewOf(g_mine, kSpace));
}

void FreeCameraForward(uint8_t* base, uint32_t out) {
  if (t_rendering && g_have) StoreAxis(base, out, kSpace.AxisToGame(g_mine.forward));
}

void FreeCameraUp(uint8_t* base, uint32_t out) {
  if (t_rendering && g_have) StoreAxis(base, out, kSpace.AxisToGame(g_mine.up));
}

}  // namespace swapforcerecomp

REX_HOOK_RAW(sub_82F47D78) {
  const uint32_t player = ctx.r3.u32, state = ctx.r4.u32;
  __imp__sub_82F47D78(ctx, base);
  if (ctx.r3.u32 == 0 && player == 0 && state) camera::FilterPad(base + state + 4);
}
