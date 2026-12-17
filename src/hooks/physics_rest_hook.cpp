// Slowly turning things at any frame rate.
//
// Havok, the physics library in the game, puts a body to rest that hardly moves any more: it remembers where the body
// was, and after every 4th and every 16th physics step looks how far it got since then. Less than 2 cm and about 4.6
// degrees (the squares 0.0004 and 0.0016 of the solver info), and the check counts as "at rest"; a few of those in a
// row, and the body's speeds are set to 0 until something wakes it. The counts are steps, not time, and the game does
// one step per frame: at 60 FPS a body gets half as far between two checks as at the console's 30. Motleyville's big
// wheel (10 degrees a second) turns on the console and stood still here, at 120 FPS also the wheels that turn three
// times as fast, and with the tech gate's wheels the way on (Core of Light #256).
//
// Here the checks run 30 times a second, as on the console: a step takes part only when a beat of 1/30 s falls into it.
// Every body in a step gets the same answer (the step's own times decide), so it doesn't matter on which thread it is
// integrated. At 30 FPS and below nothing changes.
//
// Found 2026-12-17 in the running game: the wheel's body had an angular velocity of 0 while its entity asked for
// -10 degrees a second; written back it turned, and a write watch showed the island's deactivation (sub_82D253F8)
// setting it to 0 again within 2 s. With the limits matched to the frame rate by hand it kept turning.

#include <atomic>
#include <cmath>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

REXCVAR_DEFINE_BOOL(fix_physics_rest, true, "Game",
                    "Above 30 FPS, keep the physics from stopping things that turn or move slowly (it counts frames "
                    "until something is at rest, tuned for 30 FPS)");

// In both functions that integrate bodies, where the body's step counter is about to go up; `step` is the physics
// step's info: its start, its end and its length in seconds. True skips the count and the check.
bool PhysicsRestHook(PPCRegister& step) {
  if (!REXCVAR_GET(fix_physics_rest)) return false;
  const uint8_t* info = rex::system::kernel_state()->memory()->virtual_membase() + step.u32;
  const double start = rex::memory::load_and_swap<float>(info);
  const double end = rex::memory::load_and_swap<float>(info + 4);
  const double length = rex::memory::load_and_swap<float>(info + 8);
  constexpr double kRate = 30.0;
  // Nearly the console's step or a longer one: every step, as the game does it. Nonsense isn't ours to correct.
  if (!(length > 0.0) || length * kRate > 0.95 || !(end > start)) return false;
  if (std::floor(start * kRate) != std::floor(end * kRate)) return false;
  static std::atomic<bool> logged{false};
  if (!logged.load(std::memory_order_relaxed) && !logged.exchange(true)) {
    REXLOG_INFO("Physics: at rest is checked 30 times a second (a step is {:.1f} ms long)", length * 1000.0);
  }
  return true;
}
