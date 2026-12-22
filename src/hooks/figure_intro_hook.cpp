// A shorter figure intro when a Skylander comes onto the portal (#60, option, off by default).
//
// When a figure is placed, the game's CMagicMoment (magic_moment_watch.cpp) runs through its
// states; PlayIntro (10) shows the figure with its name and catchphrase for about 4 s, measured
// 2026-10-21 as most of the 7.4 s a figure change takes. sub_829BFFF8 checks every frame whether
// the intro is over: it takes the intro's length in f30 (the magic moment's tuning, +0x34 -> +0xB4,
// or +0xC4 for a swapper, unless the figure's own intro data at +0xDC has one), compares the time
// since the intro began (+0x88 times a constant) against it at 0x829C0114 (fcmpu cr6,f0,f30) and,
// when it is longer, calls sub_829BFA10, which ends the intro the game's way (sub_829AA900 sets
// state 11, TransitionOut, and gives the camera back), and marks it done (+0x1AE).
// Found 2026-10-21 with a write watch on the state field for 11 (input script `watch`): the
// writer sub_829AA900, called from sub_829BFA10, called from sub_829BFFF8.
//
// Writing state 11 by hand during the intro skipped it but left the camera on the sky; this hook
// only shortens the length the game compares against, so the game's own ending runs.
//
// Not before the player has a character (Core of Light #272): sub_829BFA10 only ends the intro when
// sub_82A90E80 finds a character for every player who is in; for one without, it asks for a Skylander
// again. With the intro cut to 1.5 s in a challenge, the game asked again every 2.8 s without end (the
// report's log); 4 s are enough for the character to be there. So until the magic moment's player
// (+0x148) is in the character list, the length stays the game's.

#include <atomic>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

REXCVAR_DEFINE_DOUBLE(figure_intro_seconds, 0.0, "Game",
                      "How long a Skylander's intro may last when it comes onto the portal, in "
                      "seconds (0: as long as the game's, about 4 s)");

namespace {

uint32_t LoadWord(uint32_t guest_address) {
  return rex::memory::load_and_swap<uint32_t>(
      rex::system::kernel_state()->memory()->virtual_membase() + guest_address);
}

// What sub_82A90E80 answers, read only: the characters' manager (sub_82955C78 returns the word at
// 0x83133C14) has a list at +0xC, its count at +8 and its entries at +0x14, each entry's player at +0x14.
bool PlayerHasCharacter(uint32_t player) {
  const uint32_t manager = LoadWord(0x83133C14);
  const uint32_t list = manager ? LoadWord(manager + 0xC) : 0;
  if (!list) return false;
  const uint32_t count = LoadWord(list + 8);
  const uint32_t entries = LoadWord(list + 0x14);
  if (!entries || count > 16) return false;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t entry = LoadWord(entries + i * 4);
    if (entry && LoadWord(entry + 0x14) == player) return true;
  }
  return false;
}

}  // namespace

// Before 0x829C0114 (fcmpu cr6,f0,f30): f0 is the time since the intro began, f30 its length.
// Only f30 changes, and only to a shorter length; f30 is saved by the function and not read after
// the comparison. r29 is the magic moment (the function's r3), only read.
void FigureIntroLengthHook(PPCRegister& f0, PPCRegister& f30, PPCRegister& r29) {
  const double limit = REXCVAR_GET(figure_intro_seconds);
  static std::atomic<int> logged{0};
  if (logged.fetch_add(1) == 0) {
    REXLOG_INFO("Figure intro: {:.2f} s long (at {:.2f} s), limit {:.2f} s", f30.f64, f0.f64,
                limit);
  }
  // The list is only looked at once the short intro would be over.
  if (limit <= 0.0 || f30.f64 <= limit || f0.f64 <= limit) return;
  if (PlayerHasCharacter(LoadWord(r29.u32 + 0x148))) f30.f64 = limit;
}
