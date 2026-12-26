// The photo camera stops at walls and the ground (skylanders-portal portal/photo_walls.h does the way, this file only answers
// what is between two places).
//
// Havok's own hkpWorld::castRay, sub_82D0D8E8, read from the recompiled code (2026-12-26): r3 the world, r4 the ray, r5 what
// collects the hits. The game's physics manager is the object at 0x832B0C78, its world at +20 (sub_82AEB170 makes it). The places
// are in metres, 0.0254 for one of the game's units (sub_82AFEE98), the same axes.
//   - The ray, 48 bytes: from +0, to +16, +32 a filter for the parts of a body too (off), +36 the filter word, +40 a thing to
//     leave out. The game fills it the same way for its own rays (sub_82AF5A20).
//   - The filter word: the low 4 bits a layer (4, the game's for rays), bits 4 to 15 what the ray is, bits 16 to 27 what it
//     meets (EHavokCollisionFlags, World = 0x100), 0x40000000 only that second half counts, 0x80000000 not the bodies marked as
//     not to be collided with. sub_82D6EF60 says yes or no with it: with World alone the ray meets the level and no
//     Skylander, enemy, loose or breakable thing. The game sends rays for World alone too (sub_829D7B88).
//   - The collector for the nearest hit has its functions at 0x8213C068 and is started as sub_82D65C88 does it: a hit fills the
//     normal (+16), how far along the ray (+32) and the body (+96).
//   - It only reads the world, takes no lock and no memory: all of it lies on the guest's stack.
//   - The game's frame, sub_82959A48, moves the physics in its update (sub_82AF7AC8, on this thread, over when it returns),
//     has its own rays run by the other cores, waits for them (sub_82AE48B8) and then sets the renderer up (sub_82BA36C8), where
//     photo_mode_hook.cpp asks. So nothing changes the world meanwhile.
// Not read: whether a surface's normal is turned to the ray when it is met from behind. So it is turned here, and the log says so
// the first time it was needed.

#include "hooks/photo_walls_hook.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>

#include "dev/where.h"

extern "C" void __imp__sub_82D0D8E8(PPCContext& __restrict ctx, uint8_t* base);

namespace {

constexpr uint32_t kManager = 0x832B0C78, kHavokWorld = 20, kBroadPhase = 88;
constexpr uint32_t kCollector = 0x8213C068;
constexpr uint32_t kLevelOnly = 0xC1000004;
// How near the picture starts, in the game's units: sub_82B992A8 puts it into the scene's camera in every frame.
constexpr uint32_t kNearPlane = 0x83128B28;
constexpr float kUnits = 70;       // the game's units for one of the photo camera's, as in photo_mode_hook.cpp
constexpr float kMetres = 0.0254f;  // of one of the game's units
constexpr float kAhead = 15;       // without a player the camera stays around the point this far in front of it
constexpr float kFarthest = 45;    // a player further from the game's camera isn't in the picture
constexpr float kClearance = 0.5f;
constexpr int kLogged = 12;        // surfaces named in the log after opening

using skylanders::portal::PhotoHit;
using skylanders::portal::PhotoVec;

float LoadFloat(uint8_t* base, uint32_t address) { return rex::memory::load_and_swap<float>(base + address); }
void StoreFloat(uint8_t* base, uint32_t address, float v) { rex::memory::store_and_swap<float>(base + address, v); }
uint32_t Load32(uint8_t* base, uint32_t address) { return rex::memory::load_and_swap<uint32_t>(base + address); }
void Store32(uint8_t* base, uint32_t address, uint32_t v) { rex::memory::store_and_swap<uint32_t>(base + address, v); }
bool GuestPointer(uint32_t v) { return v >= 0x40000000 && v < 0xC0000000; }

PhotoVec Minus(PhotoVec a, PhotoVec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
float Dot(PhotoVec a, PhotoVec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Length(PhotoVec a) { return std::sqrt(Dot(a, a)); }

// The game's thread only.
PhotoVec g_middle;
bool g_player = false;  // the middle is player 1
bool g_started = false;
bool g_turned = false;  // a normal had to be turned to the ray, logged once
int g_log = 0;
uint32_t g_logged_object = 0;
PhotoVec g_logged_normal;

// Player 1's feet, from the place for problem reports ("<level> at x y z", the game's units). Not on something that moves: the
// place is relative to it then, and the text says so in brackets.
bool PlayerFeet(PhotoVec& feet) {
  if (!skylanders::dev::HasPlayer()) return false;
  const std::string text = skylanders::dev::PlaceText();
  const size_t at = text.rfind(" at ");
  if (at == std::string::npos || text.find('(', at) != std::string::npos) return false;
  const char* next = text.c_str() + at + 4;
  float place[3];
  for (float& v : place) {
    char* end = nullptr;
    v = std::strtof(next, &end);
    if (end == next) return false;
    next = end;
  }
  feet = {place[0] / kUnits, place[1] / kUnits, place[2] / kUnits};
  return true;
}

void StorePlace(uint8_t* base, uint32_t at, PhotoVec v) {
  constexpr float kScale = kUnits * kMetres;
  StoreFloat(base, at, v.x * kScale), StoreFloat(base, at + 4, v.y * kScale), StoreFloat(base, at + 8, v.z * kScale);
  StoreFloat(base, at + 12, 0);
}

// The nearest surface: its place as a part of the way, its normal, its body.
bool Nearest(PPCContext& ctx, uint8_t* base, PhotoVec from, PhotoVec to, float& part, PhotoVec& normal, uint32_t& object) {
  const uint32_t world = Load32(base, kManager + kHavokWorld);
  if (!GuestPointer(world) || !GuestPointer(Load32(base, world + kBroadPhase))) return false;
  PPCContext call = ctx;
  const uint32_t sp = (ctx.r1.u32 - 0x140) & ~0xFu;
  Store32(base, sp, ctx.r1.u32);  // the back chain, as stwu leaves it
  const uint32_t ray = sp + 0x60, collector = ray + 0x30;
  std::memset(base + ray, 0, 0x30 + 0x80);
  StorePlace(base, ray, from);
  StorePlace(base, ray + 16, to);
  Store32(base, ray + 36, kLevelOnly);
  Store32(base, collector, kCollector);
  StoreFloat(base, collector + 4, 1);   // a hit further along than this doesn't count
  StoreFloat(base, collector + 32, 1);  // the nearest so far
  Store32(base, collector + 36, 0xFFFFFFFF);
  Store32(base, collector + 48, 0xFFFFFFFF);
  call.r1.u64 = sp;
  call.r3.u64 = world, call.r4.u64 = ray, call.r5.u64 = collector;
  __imp__sub_82D0D8E8(call, base);
  ctx.fpscr.restoreGuestBits(ctx.fpscr.csr);
  object = Load32(base, collector + 96);
  if (!object) return false;
  normal = {LoadFloat(base, collector + 16), LoadFloat(base, collector + 20), LoadFloat(base, collector + 24)};
  part = LoadFloat(base, collector + 32);
  return true;
}

bool Ray(PPCContext& ctx, uint8_t* base, PhotoVec from, PhotoVec to, PhotoHit& hit, uint32_t& object) {
  const PhotoVec way = Minus(to, from);
  if (!(Length(way) > 1e-4f)) return false;
  float part = 0;
  PhotoVec normal;
  if (!Nearest(ctx, base, from, to, part, normal, object) || !(part >= 0 && part <= 1)) return false;
  if (Dot(normal, way) > 0) {
    normal = {-normal.x, -normal.y, -normal.z};
    if (!g_turned) {
      g_turned = true;
      REXLOG_INFO("Photo mode: a surface was met from behind, its normal is turned to the camera");
    }
  }
  hit.point = {from.x + way.x * part, from.y + way.y * part, from.z + way.z * part};
  hit.normal = normal;
  return true;
}

// Kept to every surface: the corners of the picture's near plane stay in front of it, also zoomed out (90 degrees up and down).
float Clearance(float near_plane) {
  if (!(near_plane > 0 && near_plane < 10)) return kClearance;
  return std::clamp(near_plane * std::sqrt(2 + 16.0f / 9 * 16 / 9) * 1.15f, kClearance, 1.5f);
}

}  // namespace

namespace swapforcerecomp {

void BeginPhotoWalls(const skylanders::portal::PhotoPose& first) {
  g_middle = {first.eye.x + first.forward.x * kAhead, first.eye.y + first.forward.y * kAhead,
              first.eye.z + first.forward.z * kAhead};
  PhotoVec feet;
  g_player = PlayerFeet(feet) && Length(Minus(feet, first.eye)) < kFarthest;
  if (g_player) g_middle = feet;
  g_started = true;
}

PhotoSurroundings PhotoWallsNow(PPCContext& ctx, uint8_t* base) {
  const float near_plane = LoadFloat(base, kNearPlane) / kUnits;
  PhotoSurroundings now;
  now.middle = g_middle;
  now.walls.clearance = Clearance(near_plane);
  // Behind a wall when the mode opens, the camera may go towards the player until it sees him. That needs his real place: a
  // point in front of the camera can lie in the ground.
  now.walls.two_sided = g_player;
  if (g_started) {
    g_started = false;
    g_turned = false;
    g_log = kLogged;
    g_logged_object = 0;
    REXLOG_INFO("Photo mode: the picture starts {:.3f} in front of the camera, which keeps {:.2f} to the level", near_plane,
                now.walls.clearance);
    REXLOG_INFO("Photo mode: it stays around ({:.2f}, {:.2f}, {:.2f}), {}", g_middle.x, g_middle.y, g_middle.z,
                g_player ? "player 1" : "no player found");
  }
  now.walls.ray = [&ctx, base](PhotoVec from, PhotoVec to, PhotoHit& hit) {
    uint32_t object = 0;
    if (!Ray(ctx, base, from, to, hit, object)) return false;
    if (g_log > 0 && (object != g_logged_object || Dot(g_logged_normal, hit.normal) < 0.9f)) {
      --g_log;
      g_logged_object = object;
      g_logged_normal = hit.normal;
      REXLOG_INFO("Photo mode: a surface at ({:.2f}, {:.2f}, {:.2f}), normal ({:.2f}, {:.2f}, {:.2f}), object {:08X}, seen from "
                  "({:.2f}, {:.2f}, {:.2f})",
                  hit.point.x, hit.point.y, hit.point.z, hit.normal.x, hit.normal.y, hit.normal.z, object, from.x, from.y, from.z);
    }
    return true;
  };
  return now;
}

}  // namespace swapforcerecomp
