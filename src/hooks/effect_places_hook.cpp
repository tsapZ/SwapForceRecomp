// Effects that never came back, like the disc in an elemental gate (Swap Force #95, Core of Light #139).
//
// The disc with the element's symbol in a gate's ring isn't part of the gate, it is an effect, and an effect that sits
// on a thing needs a CVfxBolt that carries it. The game has 600 of them. The first level alone keeps about 380 in use
// all the time and 499 while it loads, a fight adds up to a hundred. With none left the effect just doesn't start, and
// the gate's script (Scripts.ElementalLockState) notes it as started all the same: it never tries again, also not when
// the player leaves and comes back.
//
// Here the game gets twice as many, 96 KB more. And when a pool of effect parts does run empty, the log says so once
// per kind, so a report shows it.
//
// Found 2026-12-30 with the pools of a running game read from outside: with this pool made smaller for a few seconds
// the gate looked exactly as in the players' pictures, a ring without its disc, for good.

#include <atomic>
#include <cstdint>
#include <string>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

REXCVAR_DEFINE_BOOL(fix_missing_effects, true, "Game",
                    "Twice the room for effects that sit on things, so that none stays away (the element's symbol in "
                    "a gate); takes effect after a restart");

namespace {

// The game's own global with the class CVfxBolt.
constexpr uint32_t kBoltClass = 0x83135DCC;

uint32_t Load(uint32_t address) {
  return rex::memory::load_and_swap<uint32_t>(rex::system::kernel_state()->memory()->virtual_membase() + address);
}

// A class's name (igMetaObject +8).
std::string ClassName(uint32_t type) {
  const uint32_t name = type ? Load(type + 8) & ~1u : 0;
  if (name < 0x82000000 || name >= 0xC0000000) return "unknown";
  const char* text = reinterpret_cast<const char*>(rex::system::kernel_state()->memory()->virtual_membase() + name);
  std::string out;
  while (out.size() < 48 && text[out.size()] > ' ' && text[out.size()] < 0x7F) out += text[out.size()];
  return out;
}

}  // namespace

// Where the game sets how many things of one class its effects may have; `type` is the class, `size` the number.
void EffectPlacesHook(PPCRegister& type, PPCRegister& size) {
  if (!REXCVAR_GET(fix_missing_effects) || !type.u32 || type.u32 != Load(kBoltClass)) return;
  // The game's own number is 600; anything far from it isn't what this was tested with.
  if (size.u32 < 100 || size.u32 > 2000) return;
  REXLOG_INFO("Effects: room for {} instead of {} on things", size.u32 * 2, size.u32);
  size.u64 = size.u32 * 2;
}

// Where the game finds a pool empty; `info` is the pool's igVfxRuntimeObjectInfo (class +8, size +16).
void EffectPoolEmptyHook(PPCRegister& info) {
  static std::atomic<uint32_t> told[8]{};
  if (!info.u32) return;
  for (auto& slot : told) {
    uint32_t seen = slot.load(std::memory_order_relaxed);
    if (seen == 0 && slot.compare_exchange_strong(seen, info.u32)) {
      REXLOG_WARN("Effects: all {} {} are in use, an effect stays away (told once)", Load(info.u32 + 16),
                  ClassName(Load(info.u32 + 8)));
      return;
    }
    if (seen == info.u32) return;
  }
}
