// The run's shop in the game's own menu (Core of Light #284): the shop character opens the list Tuk sells his hats in, with the
// Soul Gems the run's seller has, for the run's coins. Nothing of it reaches the figure or the save.
//
// The menu, read in the recompiled code (2026-12-25):
// - sub_82BD2160(menus, name, what) opens a menu by its file's name; "Shop" (ui\shop.igz) lies in the town's menu archive.
//   sub_82C2E2C0, the press on a kind of ware in Tuk's first menu, does it: `what` from sub_8284D678 {+0 the menu's data,
//   +8 -2, +0x10 the menu below is still drawn, +0x14 whose controller, sub_82BCD1E0}, the data a CJuiceListItemShopItemType
//   {+8 the kind of ware} from sub_8283A9D0.
// - sub_8297DD60(system, kind, array) then lists what is for sale of that kind, as collectible trackers; sub_82C3F228 makes a
//   card of each. A Soul Gem's tracker is one that can be bought, like a hat's: {+0x30 price, +0x34 the rank it takes, +0x3C
//   seen in the shop}. Its functions: +0x3C have it already (sub_8295FB48), +0x50 name and +0x54 what it does (both
//   sub_8275B860 for a Soul Gem: no text), +0x68 what is missing for it.
// - sub_82BDCD78 writes a card, sub_82BD65A0 the name beside the list and sub_82BD6290 the text under it.
// - sub_82981A10(tracker, player) buys: 0 = done. The gold, the collection and the save are all in there.
// - The purse is a CJuiceBehaviorAbilityShopMoney: sub_82BD7FE8 fills it from sub_8298D410(…, 13, player), the player's gold;
//   sub_82BD61A8(purse, gold) writes its text. sub_82BD8D88 is the discount for butterflies.
// - sub_82C2ECA8 hears the menu's events; for its end it calls sub_82BCE018.
//
// So while our visit is on, the list is the run's three trackers, "have it" is no, their texts are ours, buying goes to the run,
// the gold is the run's coins and there is no discount. Price, rank and "seen" of the three are set for the visit and put back.

#include "hooks/shop_list_hook.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <string>
#include <vector>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

#include "hooks/gem_mark_hook.h"
#include "portal/figure_info.h"
#include "portal/run_logic.h"
#include "portal_rex/menu_draw.h"
#include "portal_rex/menu_parts.h"
#include "portal_rex/run_rules.h"
#include "portal_rex/run_seller.h"
#include "portal_rex/run_shop.h"

extern "C" void __imp__sub_8297DD60(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_8295FB48(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_8275B860(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82BD6290(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82981A10(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_8298D410(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82BD7FE8(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82BD8D88(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82C2ECA8(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82BCE018(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void sub_82BD2160(PPCContext& __restrict ctx, uint8_t* base);  // opens a menu
extern "C" void sub_828570B8(PPCContext& __restrict ctx, uint8_t* base);  // the menus
extern "C" void sub_8284D678(PPCContext& __restrict ctx, uint8_t* base);  // how a menu opens, empty
extern "C" void sub_8283A9D0(PPCContext& __restrict ctx, uint8_t* base);  // a new kind of ware, from a pool
extern "C" void sub_82431830(PPCContext& __restrict ctx, uint8_t* base);  // the pool an object lies in
extern "C" void sub_82BCD1E0(PPCContext& __restrict ctx, uint8_t* base);  // the menus' player of a controller (a bit)
extern "C" void sub_82433D18(PPCContext& __restrict ctx, uint8_t* base);  // a pointer changes from r3 to r4: counts both
extern "C" void sub_82430498(PPCContext& __restrict ctx, uint8_t* base);  // one less who holds it
extern "C" void sub_829688C8(PPCContext& __restrict ctx, uint8_t* base);  // puts a value into a sorted array
extern "C" void sub_82433D90(PPCContext& __restrict ctx, uint8_t* base);  // a text of the game from characters
extern "C" void sub_82BD61A8(PPCContext& __restrict ctx, uint8_t* base);  // the purse's text

namespace {

namespace run = skylanders::run;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kShopName = 0x82165EF4;   // "Shop"
constexpr uint32_t kKind = 5;                // hats: any kind Tuk has, the list is ours
constexpr uint32_t kPrice = 0x30, kRank = 0x34, kSeen = 0x3C;
constexpr uint32_t kOrder = 0x8295FBB8;      // how sub_8297A848 sorts the wares
constexpr uint32_t kGold = 13;
constexpr uint32_t kText = 256;              // bytes of a name or a description

struct Ware {
  uint32_t tracker = 0;
  std::string skylander, name, text;
  uint32_t price = 0, rank = 0;  // the game's
  uint8_t seen = 0;
  bool bought = false;
};

enum class Step { kClosed, kAsked, kOpen };  // kAsked: the menu's file may still load

// The game's thread writes these. The hooks that everything passes through only ask g_on.
std::vector<Ware> g_wares;
std::atomic<bool> g_on{false};
Step g_step = Step::kClosed;
uint32_t g_player = 0, g_visit = 0;
uint32_t g_purse = 0;
uint32_t g_texts = 0;     // the game reads its characters here
bool g_describes = false;  // in sub_82BD6290
bool g_hears = false;      // in sub_82C2ECA8
Clock::time_point g_since, g_used;

uint32_t Load(const uint8_t* base, uint32_t at) { return rex::memory::load_and_swap<uint32_t>(base + at); }
void Store(uint8_t* base, uint32_t at, uint32_t v) { rex::memory::store_and_swap<uint32_t>(base + at, v); }

// Calls of the game's functions on a stack of their own below the running one; what the running code left is there again after it.
class Calls {
 public:
  Calls(PPCContext& ctx, uint8_t* base) : ctx_(ctx), base_(base), saved_(ctx) { ctx_.r1.u64 = saved_.r1.u64 - 1024; }
  ~Calls() {
    ctx_ = saved_;
    ctx_.fpscr.restoreGuestBits(saved_.fpscr.csr);
  }
  Calls(const Calls&) = delete;
  Calls& operator=(const Calls&) = delete;
  uint32_t Scratch() const { return ctx_.r1.u32 + 512; }
  uint32_t operator()(PPCFunc* function, uint32_t r3 = 0, uint32_t r4 = 0, uint32_t r5 = 0) {
    ctx_.r3.u64 = r3;
    ctx_.r4.u64 = r4;
    ctx_.r5.u64 = r5;
    function(ctx_, base_);
    return ctx_.r3.u32;
  }

 private:
  PPCContext& ctx_;
  uint8_t* base_;
  const PPCContext saved_;
};

Ware* WareOf(uint32_t tracker) {
  for (Ware& ware : g_wares) {
    if (ware.tracker == tracker) return &ware;
  }
  return nullptr;
}

std::string With(std::string line, std::string_view what, std::string_view by) {
  if (const size_t at = line.find(what); at != line.npos) line.replace(at, what.size(), by);
  return line;
}

// The three as the game had them, and the visit is over.
void Close(const char* why) {
  if (g_step == Step::kClosed) return;
  g_on = false;
  g_step = Step::kClosed;
  g_purse = 0;
  uint8_t* const base = rex::system::kernel_state()->memory()->virtual_membase();
  for (const Ware& ware : g_wares) {
    Store(base, ware.tracker + kPrice, ware.price);
    Store(base, ware.tracker + kRank, ware.rank);
    base[ware.tracker + kSeen] = ware.seen;
  }
  g_wares.clear();
  REXLOG_INFO("Shop: the game's shop is closed ({})", why);
}

}  // namespace

namespace swapforcerecomp {

bool ShopListOpens(PPCContext& ctx, uint8_t* base, uint32_t interaction, uint32_t player, uint32_t visit) {
  Close("a new visit");
  g_wares.clear();
  for (const run::SellerWare& sold : run::SellerWares()) {
    if (g_wares.size() == skylanders::portal::run::kShopSize) break;
    const uint32_t tracker = GemTrackerOf(base, sold.skylander);
    if (!tracker || WareOf(tracker)) {
      REXLOG_WARN("Shop: no Soul Gem of {} in the game, the page of our own opens", sold.skylander);
      g_wares.clear();
      return false;
    }
    Ware ware;
    ware.tracker = tracker;
    ware.skylander = sold.skylander;
    const auto* sky = skylanders::menu_draw::FigureOfCharacter(sold.skylander);
    ware.name = sky ? skylanders::portal::DisplayName(sky->name) : sold.skylander;
    ware.text = skylanders::menu_draw::GermanText()
                    ? "Element %e. Schlie\xC3\x9Ft sich f\xC3\xBCr %c M\xC3\xBCnzen deinem Durchlauf an."
                    : "%e Skylander. Joins your run for %c coins.";
    ware.text = With(ware.text, "%e", sky ? skylanders::menu_draw::ElementWord(skylanders::portal::FigureElement(*sky)) : "?");
    ware.text = With(ware.text, "%c", std::to_string(skylanders::portal::run::kShopPrice));
    ware.price = Load(base, tracker + kPrice);
    ware.rank = Load(base, tracker + kRank);
    ware.seen = base[tracker + kSeen];
    g_wares.push_back(std::move(ware));
  }
  if (g_wares.empty()) return false;  // sold out: the page says so
  if (!g_texts) {
    g_texts = rex::system::kernel_state()->memory()->SystemHeapAlloc(kText);
    if (!g_texts) return false;
  }
  for (const Ware& ware : g_wares) {
    REXLOG_INFO("Shop: {}, tracker {:08X}, in the game {} gold from rank {}, picture {:08X}", ware.name, ware.tracker, ware.price,
                ware.rank, Load(base, ware.tracker + 0x10));
    Store(base, ware.tracker + kPrice, skylanders::portal::run::kShopPrice);
    Store(base, ware.tracker + kRank, 0);
    base[ware.tracker + kSeen] = 1;  // no "new" mark
  }
  g_player = player;
  g_visit = visit;
  g_step = Step::kAsked;
  g_since = g_used = Clock::now();
  g_on = true;
  {
    // As sub_82C2E2C0 opens it.
    Calls call(ctx, base);
    const uint32_t how = call.Scratch();
    call(sub_8284D678, how);
    const uint32_t kind = call(sub_8283A9D0, call(sub_82431830, interaction));
    Store(base, kind + 8, kKind);
    const uint32_t before = Load(base, how);
    Store(base, how, kind);
    call(sub_82433D18, before, kind);
    Store(base, how + 8, uint32_t(-2));
    base[how + 0x10] = 1;
    Store(base, how + 0x14, call(sub_82BCD1E0, 1u << player));
    call(sub_82BD2160, call(sub_828570B8), kShopName, how);
    call(sub_82430498, kind);
    call(sub_82430498, Load(base, how));
  }
  REXLOG_INFO("Shop: the game's shop is asked for, {} wares, {} coins", g_wares.size(), run::CurrentChoices().coins);
  return true;
}

void ShopListFrame(bool hub) {
  if (g_step == Step::kClosed) return;
  const auto now = Clock::now();
  if (!hub) {
    Close("the hub is left");
    run::SellerClosed(g_player, g_visit);
    return;
  }
  if (now - g_used > std::chrono::seconds(5)) {
    g_used = now;
    run::SellerUsed(g_player, g_visit);
  }
  if (g_step == Step::kAsked && now - g_since > std::chrono::seconds(8)) {
    Close("it did not open, the page of our own does");
    run::OpenShopPage(g_player, g_visit);
  }
}

}  // namespace swapforcerecomp

// What is for sale: the run's Soul Gems, put in as the game itself does it.
REX_HOOK_RAW(sub_8297DD60) {
  if (!g_on.load(std::memory_order_relaxed)) return __imp__sub_8297DD60(ctx, base);
  const uint32_t array = ctx.r5.u32;
  Calls call(ctx, base);
  const uint32_t value = call.Scratch(), order = value + 8;
  for (const Ware& ware : g_wares) {
    if (ware.bought) continue;
    Store(base, value, ware.tracker);
    Store(base, order, kOrder);
    call(sub_829688C8, array, value, order);
  }
  if (g_step == Step::kAsked) {
    g_step = Step::kOpen;
    REXLOG_INFO("Shop: the game's shop opens");
  }
}

REX_HOOK_RAW(sub_8295FB48) {
  if (g_on.load(std::memory_order_relaxed)) {
    if (const Ware* ware = WareOf(ctx.r3.u32)) {
      ctx.r3.u64 = ware->bought ? 1 : 0;
      return;
    }
  }
  __imp__sub_8295FB48(ctx, base);
}

// A Soul Gem's name, and in the text under the list what we say of it.
REX_HOOK_RAW(sub_8275B860) {
  if (g_on.load(std::memory_order_relaxed)) {
    if (const Ware* ware = WareOf(ctx.r4.u32)) {
      const std::string& text = g_describes ? ware->text : ware->name;
      std::memset(base + g_texts, 0, kText);
      std::memcpy(base + g_texts, text.data(), std::min<size_t>(text.size(), kText - 1));
      const uint32_t out = ctx.r3.u32;
      {
        Calls call(ctx, base);
        call(sub_82433D90, out, g_texts);
      }
      ctx.r3.u64 = out;
      return;
    }
  }
  __imp__sub_8275B860(ctx, base);
}

REX_HOOK_RAW(sub_82BD6290) {
  g_describes = g_on.load(std::memory_order_relaxed);
  __imp__sub_82BD6290(ctx, base);
  g_describes = false;
}

REX_HOOK_RAW(sub_82981A10) {
  Ware* const ware = g_on.load(std::memory_order_relaxed) ? WareOf(ctx.r3.u32) : nullptr;
  if (!ware) return __imp__sub_82981A10(ctx, base);
  if (!ware->bought) ware->bought = run::Buy(ware->skylander);
  const uint32_t coins = run::CurrentChoices().coins;
  REXLOG_INFO("Shop: {} {}, {} coins left", ware->name, ware->bought ? "bought" : "not bought", coins);
  if (g_purse) {
    Calls call(ctx, base);
    call(sub_82BD61A8, g_purse, coins);
  }
  ctx.r3.u64 = ware->bought ? 0 : 1;
}

REX_HOOK_RAW(sub_8298D410) {
  if (g_on.load(std::memory_order_relaxed) && ctx.r4.u32 == kGold) {
    ctx.f1.f64 = double(run::CurrentChoices().coins);
    return;
  }
  __imp__sub_8298D410(ctx, base);
}

REX_HOOK_RAW(sub_82BD7FE8) {
  if (g_on.load(std::memory_order_relaxed)) g_purse = ctx.r3.u32;
  __imp__sub_82BD7FE8(ctx, base);
}

REX_HOOK_RAW(sub_82BD8D88) {
  if (g_on.load(std::memory_order_relaxed)) {
    ctx.f1.f64 = 0.0;
    return;
  }
  __imp__sub_82BD8D88(ctx, base);
}

REX_HOOK_RAW(sub_82C2ECA8) {
  g_hears = g_step == Step::kOpen;
  __imp__sub_82C2ECA8(ctx, base);
  g_hears = false;
}

REX_HOOK_RAW(sub_82BCE018) {
  __imp__sub_82BCE018(ctx, base);
  if (!g_hears) return;
  g_hears = false;
  Close("by the player");
  run::SellerClosed(g_player, g_visit);
}
