// The game's clock in slow motion at high frame rates.
//
// The engine keeps its time in whole ticks of 1/8192 s. Every frame its clock (sub_82B0E7E0, the object at 0x832B3E5C)
// multiplies the frame's time by the game speed ([0x83209B18] +0x148, times the slow-motion curve at +0xA8), turns that
// into ticks, cuts them to a whole number and adds them to the game time (+4). What is cut off is lost: next to nothing
// at normal speed, but in very slow motion a frame is only a few ticks long, and above 60 FPS less than one. At game
// speed 0.01 and 120 FPS every frame adds 0.68 -> 0 ticks, so the game's time stands still, and whatever waits for it
// waits on. Measured 2026-12-16 in the hub, the speed set by hand for 5 s each: at 0.01 the clock got 0 % of its time
// at 120 FPS and 73 % at 60 FPS, at 0.1 88 % and 97 %, at 1 all of it.
//
// SuperChargers, the same engine, got stuck in the slow motion of a vehicle part's toolbox this way (Core of Light
// #230). Two timers in the game's classes add up their time the same way, each with its own cut.
//
// Here the rest that gets cut off is kept and added to the same clock's or timer's next frame, so the sum is right at
// any speed and any frame rate. A frame still adds whole ticks only, as the game expects.

#include <atomic>
#include <cmath>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/ppc/context.h>

REXCVAR_DEFINE_BOOL(fix_slow_motion, true, "Game",
                    "Keep the game's clock and timers running in slow motion at high frame rates (the game cuts each "
                    "frame's time to whole 1/8192 s, which is nothing at all in very slow motion)");

namespace {

// The rests, by the clock's or timer's guest address. Two of them on one place only lose their rest to each other,
// which is what the game does all the time.
struct Rest {
  std::atomic<uint32_t> owner{0};
  std::atomic<double> ticks{0.0};
};
constexpr uint32_t kRests = 256;
Rest g_rests[kRests];

// No frame is a minute long: such a value is none of ours to correct.
constexpr double kMostTicks = 60.0 * 8192.0;

}  // namespace

// Right before the game cuts `ticks` to a whole number (fctiwz); `owner` is the object they are added to. The ticks are
// negative: the game multiplies by -8192 and subtracts.
void TickRestHook(PPCRegister& ticks, PPCRegister& owner) {
  if (!REXCVAR_GET(fix_slow_motion) || !(std::abs(ticks.f64) < kMostTicks)) return;
  Rest& rest = g_rests[(owner.u32 * 2654435761u) >> 24];
  double sum = ticks.f64;
  if (rest.owner.load(std::memory_order_relaxed) == owner.u32) sum += rest.ticks.load(std::memory_order_relaxed);
  const double whole = std::trunc(sum);
  rest.owner.store(owner.u32, std::memory_order_relaxed);
  rest.ticks.store(sum - whole, std::memory_order_relaxed);
  ticks.f64 = whole;
}
