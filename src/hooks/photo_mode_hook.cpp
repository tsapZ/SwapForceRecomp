// The photo mode: the game stands still without its display, and the camera flies (skylanders-portal portal_rex/photo_mode.h
// has the menu, the controls and the pictures).
//
// All of it is the game's own, found in the recompiled code and its class lists (2026-12-24/25):
//   - Its clock, the object at 0x832B3E5C, has a byte at +0x10: while it is set, sub_82B0E7E0 gives every frame a time of 0
//     (tick_rest_hook.cpp has the clock's story). The game's frame, sub_82959A48, clears the byte (sub_829A1628) before it
//     asks the clock as long as no pause of its own is on, so set once it did nothing: everything went on moving (seen in the
//     pictures of a run, 2026-12-26). So it is set for the clock's own call only, every time, and is 0 again for all who ask
//     for a pause. With a time of 0 the game's update, sub_829C8308, takes the way it has for that: nothing moves, the
//     effects get 0 as well, and music and sounds go on.
//   - The script functions disableHud and enableHud put the display away and bring it back, for cutscenes: sub_82BD0C40 puts an
//     empty screen on the stack of the UI at [0x83131324] (+52, its count at +8), sub_82BD0C18 takes the last one off again.
//     A notice of what to do next ("Talk To Flynn") is drawn even then (igJuiceProject _renderWhenDisabled). So the contexts
//     all of these screens belong to (CJuiceManager _contexts, +0x14, four of them) get their own switch as well, igJuiceContext
//     _disableRender at +0x80: every drawing function of the screens (sub_82648630, sub_8264F510, sub_826721F0, sub_8266FA08) asks
//     it first.
//   - The renderer's set-up of a frame, sub_82B992A8, asks the CCameraSystem for everything it needs: sub_82A02168 builds the
//     view matrix from _cameraModel (+0x30: place, then three angles), sub_82A00530 the direction it looks in and
//     sub_82A004D8 the one that is up, sub_82A04CE8 the picture's horizontal angle in radians. While the mode is open those
//     four answer with the photo camera's, to whoever asks (what is far away is left out by the same matrix). The game's
//     camera itself stays where it was.

#include "hooks/free_camera_hook.h"
#include "hooks/photo_marks_hook.h"
#include "hooks/photo_mode_hook.h"
#include "hooks/photo_walls_hook.h"

#include <atomic>
#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

#include "dev/where.h"
#include "portal/photo_view.h"
#include "portal_rex/photo_mode.h"

extern "C" void __imp__sub_82B0E7E0(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82B992A8(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82A02168(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82A00530(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82A004D8(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82A04CE8(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82BD0C40(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82BD0C18(PPCContext& __restrict ctx, uint8_t* base);

namespace {

constexpr uint32_t kClock = 0x832B3E5C, kPaused = 0x10;  // the object itself, no pointer to it
constexpr uint32_t kScreens = 0x83131324, kStack = 52, kCount = 8;
constexpr uint32_t kContexts = 0x14, kContextCount = 4, kNotDrawn = 0x80;
constexpr uint32_t kModel = 0x30;     // in the CCameraSystem
constexpr uint32_t kViewport = 44, kAspect = 8;  // in the renderer, in its view
constexpr float kUnits = 70;  // the game's units for one of the photo camera's (as in SuperChargers)

uint32_t Load32(uint8_t* base, uint32_t address) { return rex::memory::load_and_swap<uint32_t>(base + address); }
void Store32(uint8_t* base, uint32_t address, uint32_t v) { rex::memory::store_and_swap<uint32_t>(base + address, v); }
float LoadFloat(uint8_t* base, uint32_t address) { return rex::memory::load_and_swap<float>(base + address); }
void StoreFloat(uint8_t* base, uint32_t address, float v) { rex::memory::store_and_swap<float>(base + address, v); }
bool GuestPointer(uint32_t v) { return v >= 0x40000000 && v < 0xC0000000; }

// The camera whose four answers are ours, 0 while the mode is closed.
std::atomic<uint32_t> g_camera{0};
float g_view[16];
skylanders::portal::PhotoVec g_forward, g_up;
float g_angle = 0;

// The game's thread only.
bool g_active = false;       // the mode is on: time stopped, display away
uint32_t g_screens = 0;      // whose display we put away
bool g_reading = false;      // the frame before that: what the game's own camera answers is kept
uint32_t g_read_camera = 0;  // the one that answered
float g_read_view[16];
float g_read_angle = 0;
skylanders::portal::PhotoPose g_first;

// A function of the game's in the middle of its frame: the registers are back afterwards.
void Call(PPCContext& ctx, uint8_t* base, void (*function)(PPCContext& __restrict, uint8_t*)) {
  const PPCContext saved = ctx;
  const uint32_t sp = (saved.r1.u32 - 0x100) & ~0xFu;
  Store32(base, sp, saved.r1.u32);  // the back chain, as stwu leaves it
  ctx.r1.u64 = sp;
  function(ctx, base);
  ctx = saved;
  ctx.fpscr.restoreGuestBits(saved.fpscr.csr);
}

// Every screen of the game's: drawn or not. What the switches were is kept for the way back.
void DrawScreens(uint8_t* base, bool drawn) {
  static uint8_t was[kContextCount] = {};
  const uint32_t screens = Load32(base, kScreens);
  if (!GuestPointer(screens)) return;
  for (uint32_t i = 0; i < kContextCount; ++i) {
    const uint32_t context = Load32(base, screens + kContexts + 4 * i);
    if (!GuestPointer(context)) continue;
    if (!drawn) was[i] = base[context + kNotDrawn];
    base[context + kNotDrawn] = drawn ? was[i] : 1;
  }
}

float Aspect(uint8_t* base, uint32_t renderer) {
  const uint32_t view = Load32(base, renderer + kViewport);
  const float aspect = GuestPointer(view) ? LoadFloat(base, view + kAspect) : 0;
  return aspect > 0.2f && aspect < 10 ? aspect : 16.0f / 9;
}

// Starts from what the game's own camera answered in this frame.
void Begin(PPCContext& ctx, uint8_t* base, uint32_t renderer) {
  if (!g_read_camera || !skylanders::portal::PoseOfView(g_read_view, kUnits, g_first) ||
      !(g_read_angle > 0.02f && g_read_angle < 3.1f)) {
    skylanders::EndPhotoMode("the camera can't be read");
    return;
  }
  g_first.fov = skylanders::portal::VerticalFov(g_read_angle, Aspect(base, renderer));
  g_screens = Load32(base, kScreens);
  if (GuestPointer(g_screens)) {
    Call(ctx, base, __imp__sub_82BD0C40);
    DrawScreens(base, false);
  }
  g_active = true;
  REXLOG_INFO("Photo mode: the game's time stands still, camera {:08X} at {} {} {}, {} degrees", g_read_camera,
              g_first.eye.x * kUnits, g_first.eye.y * kUnits, g_first.eye.z * kUnits, g_first.fov);
  swapforcerecomp::BeginPhotoWalls(g_first);
  swapforcerecomp::BeginPhotoMarks(base);
}

void End(PPCContext& ctx, uint8_t* base) {
  g_camera = 0;
  // Another level may have made its display anew by now: that one we never put away.
  if (GuestPointer(g_screens) && Load32(base, kScreens) == g_screens) {
    DrawScreens(base, true);
    Call(ctx, base, __imp__sub_82BD0C18);
  }
  g_active = false;
  swapforcerecomp::EndPhotoMarks();
  REXLOG_INFO("Photo mode: the game's time goes on");
}

void Frame(PPCContext& ctx, uint8_t* base, uint32_t renderer) {
  using namespace skylanders::portal;
  const auto around = swapforcerecomp::PhotoWallsNow(ctx, base);
  const PhotoPose pose = skylanders::PhotoCameraFrame(g_first, around.middle, around.walls);
  ViewOfPose(pose, kUnits, g_view);
  g_forward = pose.forward;
  g_up = pose.up;
  g_angle = HorizontalFov(pose.fov, Aspect(base, renderer));
  g_camera = g_read_camera;
}

void Answer(uint8_t* base, uint32_t out, const skylanders::portal::PhotoVec& v) {
  StoreFloat(base, out, v.x);
  StoreFloat(base, out + 4, v.y);
  StoreFloat(base, out + 8, v.z);
}

}  // namespace

namespace swapforcerecomp {

bool PhotoModeCanOpen() {
  auto* kernel = rex::system::kernel_state();
  if (!kernel || !kernel->memory() || !skylanders::dev::HasPlayer()) return false;
  uint8_t* base = kernel->memory()->virtual_membase();
  const uint32_t screens = Load32(base, kScreens);
  if (base[kClock + kPaused] || !GuestPointer(screens)) return false;
  const uint32_t stack = Load32(base, screens + kStack);
  return GuestPointer(stack) && Load32(base, stack + kCount) == 0;
}

}  // namespace swapforcerecomp

void NoteSceneCamera(uint8_t* base, uint32_t camera);  // player_place_hook.cpp

// The clock's update, once a frame and in the loops of a load: r3 = the clock. The first to see that the mode has closed, as
// the renderer below may not come any more (a load began).
REX_HOOK_RAW(sub_82B0E7E0) {
  const bool ours = ctx.r3.u32 == kClock;
  if (ours && g_active && !skylanders::PhotoModeOpen()) End(ctx, base);
  if (!ours || !g_active) return __imp__sub_82B0E7E0(ctx, base);
  const uint8_t was = base[kClock + kPaused];
  base[kClock + kPaused] = 1;
  __imp__sub_82B0E7E0(ctx, base);
  base[kClock + kPaused] = was;
}

// The renderer's set-up of a frame: r3 = the renderer, r4 = the scene's camera.
REX_HOOK_RAW(sub_82B992A8) {
  const uint32_t renderer = ctx.r3.u32, scene_camera = ctx.r4.u32;
  const bool open = skylanders::PhotoModeOpen();
  if (g_active && !open) End(ctx, base);
  if (g_active) Frame(ctx, base, renderer);
  g_reading = open && !g_active;
  if (g_reading) g_read_camera = 0;
  // The free camera answers for the renderer only, also in the frame the photo mode starts from.
  if (!g_active) swapforcerecomp::BeginFreeCamera();
  __imp__sub_82B992A8(ctx, base);
  swapforcerecomp::EndFreeCamera();
  if (g_reading) {
    g_reading = false;
    Begin(ctx, base, renderer);
  }
  NoteSceneCamera(base, scene_camera);
}

// The view matrix: r3 = where to, r4 = the CCameraSystem.
REX_HOOK_RAW(sub_82A02168) {
  const uint32_t out = ctx.r3.u32, camera = ctx.r4.u32;
  __imp__sub_82A02168(ctx, base);
  swapforcerecomp::FreeCameraView(base, out);
  if (g_camera && g_camera == camera) {
    for (uint32_t i = 0; i < 16; ++i) StoreFloat(base, out + 4 * i, g_view[i]);
  } else if (g_reading && !g_read_camera) {
    for (uint32_t i = 0; i < 16; ++i) g_read_view[i] = LoadFloat(base, out + 4 * i);
    g_read_camera = camera;
  }
}

// The direction it looks in: r3 = where to, r4 = the camera's model.
REX_HOOK_RAW(sub_82A00530) {
  const uint32_t out = ctx.r3.u32, model = ctx.r4.u32;
  __imp__sub_82A00530(ctx, base);
  swapforcerecomp::FreeCameraForward(base, out);
  if (g_camera && g_camera + kModel == model) Answer(base, out, g_forward);
}

// The direction that is up, the same way.
REX_HOOK_RAW(sub_82A004D8) {
  const uint32_t out = ctx.r3.u32, model = ctx.r4.u32;
  __imp__sub_82A004D8(ctx, base);
  swapforcerecomp::FreeCameraUp(base, out);
  if (g_camera && g_camera + kModel == model) Answer(base, out, g_up);
}

// The picture's horizontal angle in radians: r3 = the CCameraSystem, the answer in f1.
REX_HOOK_RAW(sub_82A04CE8) {
  const uint32_t camera = ctx.r3.u32;
  __imp__sub_82A04CE8(ctx, base);
  swapforcerecomp::FreeCameraAcross(ctx, base, camera);
  if (g_camera && g_camera == camera) {
    ctx.f1.f64 = g_angle;
  } else if (g_reading) {
    g_read_angle = float(ctx.f1.f64);
  }
}
