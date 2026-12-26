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
// - The preview shows a tracker's material, the handle at +0x10 (a resolved handle has its object at +0x14). All Soul Gems have
//   the same one, soulGemCollectibleIcon: {+0x30 a list of attribute lists}, in the first an igTextureBindAttr2 {+0x10 the
//   igTextureAttr2 {+0x3C the handle of the igImage2}}. Its texture, 368 x 256, is stored bottom row first and drawn 1.13 wide to 1.
//
// So while our visit is on, the list is the run's three trackers, "have it" is no, their texts are ours, buying goes to the run,
// the gold is the run's coins and there is no discount. The preview's texture shows the picture of the one that is chosen (only the
// six words for the GPU change, as in portal_rex/gem_mark.h). Price, rank and "seen" of the three are set for the visit and put back.

#include "hooks/shop_list_hook.h"

#include <algorithm>
#include <array>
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
#include <rex/system/xmemory.h>
#include <rex/thread/mutex.h>

#include "game/toy_images.h"
#include "hooks/gem_mark_hook.h"
#include "portal/figure_info.h"
#include "portal/gem_picture.h"
#include "portal/run_logic.h"
#include "portal_rex/menu_draw.h"
#include "portal_rex/menu_parts.h"
#include "portal_rex/portal_menu.h"
#include "portal_rex/run_rules.h"
#include "portal_rex/run_seller.h"
#include "portal_rex/run_shop.h"

extern "C" void __imp__sub_8297DD60(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_8295FB48(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_8275B860(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82BDCD78(PPCContext& __restrict ctx, uint8_t* base);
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
  uint16_t id = 0, variant = 0;
  bool pictured = false;  // its picture is in its place of g_places
};

// The preview's texture: the place of its fetch constant, that as the game made it, and which of ours it shows.
constexpr uint32_t kPreviewWidth = 368, kPreviewHeight = 256;
constexpr uint32_t kWidth = 384, kHeight = 256;  // ours, a multiple of 64 wide
constexpr int kSquare = 340;                     // so wide is what looks as wide as the whole height
struct Preview {
  uint32_t fetch = 0;
  skylanders::portal::FetchWords was{};
  int shown = -1;
  bool refused = false;
  bool told = false;
};

enum class Step { kClosed, kAsked, kOpen };  // kAsked: the menu's file may still load

// The game's thread writes these. The hooks that everything passes through only ask g_on.
std::vector<Ware> g_wares;
Preview g_preview;
uint32_t g_chosen = 0;                 // the tracker on the card
struct Place {
  uint32_t block = 0, physical = 0;
};
std::array<Place, skylanders::portal::run::kShopSize> g_places;  // the pictures' memory, kept for the next visit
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

skylanders::portal::FetchWords Words(const uint8_t* base, uint32_t at) {
  skylanders::portal::FetchWords out;
  for (uint32_t k = 0; k < out.size(); ++k) out[k] = Load(base, at + 4 * k);
  return out;
}
void PutWords(uint8_t* base, uint32_t at, const skylanders::portal::FetchWords& words) {
  for (uint32_t k = 0; k < words.size(); ++k) Store(base, at + 4 * k, words[k]);
}

bool Object(uint32_t v) { return v >= 0x40000000 && v < 0xC0000000 && !(v & 3); }

// The igImage2 of a tracker's material, 0 while it isn't loaded or when it isn't as expected.
uint32_t PreviewImage(const uint8_t* base, uint32_t tracker) {
  constexpr uint32_t kMaterial = 0x82091284, kBind = 0x822C1648, kTexture = 0x822C1590, kImage = 0x822BBAB8;
  const auto behind = [&](uint32_t at) {  // the object of the handle at `at`
    const uint32_t handle = Load(base, at);
    const uint32_t object = Object(handle) ? Load(base, handle + 0x14) : 0;
    return Object(object) ? object : 0;
  };
  const uint32_t material = behind(tracker + 0x10);
  if (!material || Load(base, material) != kMaterial) return 0;
  const uint32_t lists = Load(base, material + 0x30);
  if (!Object(lists) || !Load(base, lists + 8) || !Object(Load(base, lists + 0x14))) return 0;
  const uint32_t list = Load(base, Load(base, lists + 0x14));
  if (!Object(list)) return 0;
  const uint32_t count = Load(base, list + 8), items = Load(base, list + 0x10);
  if (count > 32 || !Object(items)) return 0;
  for (uint32_t k = 0; k < count; ++k) {
    const uint32_t bind = Load(base, items + 4 * k);
    if (!Object(bind) || Load(base, bind) != kBind) continue;
    const uint32_t texture = Load(base, bind + 0x10);
    if (!Object(texture) || Load(base, texture) != kTexture) continue;
    const uint32_t image = behind(texture + 0x3C);
    if (image && Load(base, image) == kImage) return image;
  }
  return 0;
}

// The figure's picture in the middle, see-through beside it, bottom row first.
std::vector<uint8_t> PreviewPicture(const skylanders::FigureImage& from) {
  std::vector<uint8_t> out(size_t(kWidth) * kHeight * 4);
  constexpr int left = (int(kWidth) - kSquare) / 2;
  const auto along = [](int at, int length, int size) {
    return std::clamp((at + 0.5f) * size / length - 0.5f, 0.0f, float(size - 1));
  };
  for (int y = 0; y < int(kHeight); ++y) {
    const float fy = along(y, int(kHeight), from.height);
    const int y0 = int(fy), y1 = std::min(y0 + 1, from.height - 1);
    for (int x = 0; x < kSquare; ++x) {
      const float fx = along(x, kSquare, from.width);
      const int x0 = int(fx), x1 = std::min(x0 + 1, from.width - 1);
      uint8_t* const to = &out[(size_t(int(kHeight) - 1 - y) * kWidth + left + x) * 4];
      for (int c = 0; c < 4; ++c) {
        const auto at = [&](int px, int py) { return float(from.rgba[(size_t(py) * from.width + px) * 4 + c]); };
        const float top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * (fx - x0);
        const float bottom = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * (fx - x0);
        to[c] = uint8_t(top + (bottom - top) * (fy - y0) + 0.5f);
      }
    }
  }
  return out;
}

// Puts a ware's picture where the GPU reads it; false while it is still read.
bool PlacePicture(size_t which) {
  Ware& ware = g_wares[which];
  if (ware.pictured) return true;
  const auto image = swapforcerecomp::ToyPicture(ware.id, ware.variant);
  if (!image || image->width < 1 || image->height < 1) return false;
  auto* memory = rex::system::kernel_state()->memory();
  const std::vector<uint8_t> picture = PreviewPicture(*image);
  Place& place = g_places[which];
  if (!place.block) {
    const uint32_t block = memory->SystemHeapAlloc(uint32_t(picture.size()), 4096, rex::memory::kSystemHeapPhysical);
    if (!block) return false;
    const uint32_t physical = memory->GetPhysicalAddress(block);
    if (physical == UINT32_MAX) {
      memory->SystemHeapFree(block);
      return false;
    }
    place = {block, physical};
  }
  std::memcpy(memory->TranslatePhysical(place.physical), picture.data(), picture.size());
  // The renderer is told of the write, as gem_mark.cpp does.
  memory->TriggerPhysicalMemoryCallbacks(rex::thread::global_critical_region::AcquireDirect(), place.block,
                                         uint32_t(picture.size()), true, true);
  ware.pictured = true;
  return true;
}

// The preview shows the one on the card. Asked every frame: the texture is there after its first draw, the picture once it is read.
void ShowChosen(PPCContext& ctx, uint8_t* base) {
  if (g_step != Step::kOpen || g_preview.refused) return;
  // Once a visit, when it still isn't there after five seconds.
  const auto waits = [&](const char* what, uint32_t at) {
    if (g_preview.told || Clock::now() - g_since < std::chrono::seconds(5)) return;
    g_preview.told = true;
    REXLOG_WARN("Shop: the preview keeps the game's picture, {} ({:08X}, card {:08X})", what, at, g_chosen);
  };
  const auto ware = std::find_if(g_wares.begin(), g_wares.end(), [](const Ware& w) { return w.tracker == g_chosen; });
  if (ware == g_wares.end()) return waits("its card is none of ours", 0);
  const int which = int(ware - g_wares.begin());
  if (which == g_preview.shown) return;
  if (!g_preview.fetch) {
    const uint32_t image = PreviewImage(base, g_chosen);
    const uint32_t fetch = image ? swapforcerecomp::TextureFetchOf(ctx, base, image) : 0;
    if (!fetch) return waits(image ? "its texture isn't there" : "its material isn't as expected", image ? image : Load(base, g_chosen + 0x10));
    const auto was = Words(base, fetch);
    if (!skylanders::portal::IsPicture(was, kPreviewWidth, kPreviewHeight)) {
      REXLOG_WARN("Shop: the preview's texture is not as expected, it keeps the game's picture");
      g_preview.refused = true;
      return;
    }
    g_preview.fetch = fetch;
    g_preview.was = was;
  }
  if (!PlacePicture(size_t(which))) return waits("the figure's picture isn't read", 0);
  PutWords(base, g_preview.fetch, skylanders::portal::WithPicture(g_preview.was, g_places[size_t(which)].physical, kWidth, kHeight));
  g_preview.shown = which;
  REXLOG_INFO("Shop: the preview shows {}", ware->name);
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
  if (g_preview.shown >= 0 &&
      Words(base, g_preview.fetch) == skylanders::portal::WithPicture(g_preview.was, g_places[size_t(g_preview.shown)].physical,
                                                                      kWidth, kHeight)) {
    PutWords(base, g_preview.fetch, g_preview.was);
  }
  g_preview = {};
  g_chosen = 0;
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
    if (ware.name.ends_with(" Bottom")) ware.name.resize(ware.name.size() - 7);  // a Swapper comes whole
    if (sky) ware.id = sky->id, ware.variant = sky->variant;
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

void ShopListFrame(PPCContext& ctx, uint8_t* base, bool hub) {
  if (g_step == Step::kClosed) return;
  const auto now = Clock::now();
  if (!hub) {
    Close("the hub is left");
    run::SellerClosed(g_player, g_visit);
    return;
  }
  ShowChosen(ctx, base);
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
      if (g_describes) g_chosen = ware->tracker;  // every row is written each frame, the text under the list only for the chosen one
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

// Only for the menu's purse (sub_82BD7FE8) and the scripts' question for a value (sub_827BB748), told by where the call returns to:
// the toy's save asks here too (sub_82AA56C8 whether to write, sub_82AA40D8 what), and would put the coins on the
// figure as its gold.
static bool ForTheMenu(uint32_t returns_to) {
  return (returns_to > 0x82BD7FE8 && returns_to < 0x82BD7FE8 + 72 * 4) ||
         (returns_to > 0x827BB748 && returns_to < 0x827BB748 + 35 * 4);
}

REX_HOOK_RAW(sub_8298D410) {
  if (g_on.load(std::memory_order_relaxed) && ctx.r4.u32 == kGold && ForTheMenu(uint32_t(ctx.lr))) {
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
