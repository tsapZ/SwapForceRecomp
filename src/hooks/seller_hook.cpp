// The shop character in Woodburrow, only in a Soul Gem run with the shop (run_soul_gems, run_shop and run_seller, all off by
// default). Who he is: kSeller below, one line. Who has the shop is the library's (portal_rex/run_seller.h), the page too
// (run_shop.h). Without such a run the hook here goes straight on to the game's own function.
//
// Nobody is made and nobody is taken away: the hub has thirteen states (town_state1 to 13) and four townspeople who only chat, at
// other places in each. In every state but the first one of them stands beside the arena, within 200 of -1870 -1110 456; in the first
// the nearest is Townsperson1 at -1781 -486 453 (all read from the level files, 2026-12-25). The press on that one opens the
// game's own shop menu with the run's Soul Gems (shop_list_hook.cpp) instead of the chat, or our page. Tuk keeps his shop.
//
// The press, read in the recompiled code (2026-12-25): a CInteraction (vtable 8205E2EC) has at +0x10 a handle to its entity, at
// +0x24 the state and at +0x28 the number of the player who pressed. A press that got through sets the state to 5, "interacted"
// (sub_82A21128, sub_82A1ED10), which calls sub_82A1E278: the sound, the event and the message to the entity.
// state 4 is somebody who is still holding the button and has a function of its own; a run with a log of both showed a short press on
// Ari in SuperChargers go from 3 (the button shows) straight to 5. For the shop character in
// such a run that call is left out: his script hears nothing of the press. Nothing is written into the game.

#include "hooks/seller_hook.h"
#include "hooks/shop_list_hook.h"

#include <algorithm>
#include <array>
#include <string_view>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#include "dev/where.h"
#include "portal_rex/run_seller.h"
#include "portal_rex/run_shop.h"

// The library's (portal_rex/run_rules.cpp).
REXCVAR_DECLARE(bool, run_soul_gems);
REXCVAR_DECLARE(bool, run_shop);
REXCVAR_DECLARE(bool, run_seller);

extern "C" void __imp__sub_82A1E278(PPCContext& __restrict ctx, uint8_t* base);

namespace swapforcerecomp {
namespace {

// Who sells: "Townsperson" and the number for each of the hub's states, 1 to 13.
constexpr std::string_view kSeller = "Townsperson", kSellerNumber = "1323133333313";
// The hub's thirteen states, as the game names their archives (town_state1.pak and so on), in lower case.
constexpr std::string_view kHub = "town_state";
bool IsHub(std::string_view level) {
  if (const size_t slash = level.find_last_of("/\\"); slash != level.npos) level.remove_prefix(slash + 1);
  return level.size() > kHub.size() &&
         level.find_first_not_of("0123456789", kHub.size()) == level.npos &&  // not the scenes, town_state3_birdentry
         std::equal(level.begin(), level.begin() + kHub.size(), kHub.begin(), kHub.end(),
                    [](char a, char b) { return (a >= 'A' && a <= 'Z' ? char(a + 32) : a) == b; });
}

// The one who sells in this state of the hub (IsHub(level) is true).
std::string SellerIn(std::string_view level) {
  size_t state = 0;
  for (const char c : level.substr(level.find_last_not_of("0123456789") + 1)) state = state * 10 + size_t(c - '0');
  return state >= 1 && state <= kSellerNumber.size() ? std::string(kSeller) + kSellerNumber[state - 1] : std::string();
}

constexpr uint32_t kEntityHandle = 0x10, kWhoPressed = 0x28;  // of a CInteraction
constexpr uint32_t kEntityName = 0x108;                       // CEntity mName

bool g_in_hub = false;            // the library was told so
bool g_there = false;             // it asked for him in this visit of the hub
std::array<uint32_t, 2> g_age{};  // frames of player 1 since each player was last seen
constexpr uint32_t kGoneAfter = 30;

uint32_t Load(uint8_t* base, uint32_t at) { return rex::memory::load_and_swap<uint32_t>(base + at); }
bool GuestPointer(uint32_t v) { return v >= 0x40000000 && v < 0xC0000000; }

// The object behind the handle at `at`: at +20 of the handle's object when none of the bits 0x03000000 is set in its first word
// (else the game goes through a lock: 0 then, and the press stays the game's), as sub_82A1E278 itself does it.
uint32_t Behind(uint8_t* base, uint32_t at) {
  const uint32_t handle = Load(base, at);
  if (!GuestPointer(handle) || (Load(base, handle) & 0x03000000)) return 0;
  const uint32_t object = Load(base, handle + 20);
  return GuestPointer(object) ? object : 0;
}

// An entity's name without the level in front ("Town.Townsperson3" and "Townsperson3" are both his). Bit 0 of a text's address is a tag.
std::string NameOf(uint8_t* base, uint32_t entity) {
  const uint32_t text = Load(base, entity + kEntityName) & ~1u;
  std::string name;
  if (!GuestPointer(text)) return name;
  for (uint32_t k = 0; k < 80 && base[text + k]; ++k) name += char(base[text + k]);
  if (const size_t dot = name.rfind('.'); dot != std::string::npos) name.erase(0, dot + 1);
  return name;
}

// True when the press was the shop keeper's: the game's part of it is left out then.
bool Pressed(PPCContext& ctx, uint8_t* base, uint32_t interaction, std::string_view level) {
  const uint32_t entity = Behind(base, interaction + kEntityHandle);
  if (!entity) {
    REXLOG_INFO("Seller: a press on something without an entity");
    return false;
  }
  const std::string name = NameOf(base, entity);
  if (name.empty() || name != SellerIn(level)) {
    REXLOG_INFO("Seller: a press on \"{}\", not the shop keeper", name);
    return false;
  }
  const uint32_t player = Load(base, interaction + kWhoPressed);
  if (player >= g_age.size()) {
    REXLOG_WARN("Seller: talked to by nobody who plays ({})", player);
    return false;
  }
  const auto answer = skylanders::run::SellerTalkedTo(player);
  if (answer.open && !ShopListOpens(ctx, base, interaction, player, answer.visit)) {
    skylanders::run::OpenShopPage(player, answer.visit);
  }
  return true;
}

}  // namespace

bool SellerWanted() { return REXCVAR_GET(run_seller) && REXCVAR_GET(run_shop) && REXCVAR_GET(run_soul_gems); }

void SellerFrame(PPCContext& ctx, uint8_t* base, const std::string& level, uint32_t player) {
  if (!SellerWanted() || !IsHub(level)) {
    ShopListFrame(ctx, base, false);
    if (g_in_hub) skylanders::run::SellerFrame({});
    g_in_hub = g_there = false;
    return;
  }
  if (player < g_age.size()) g_age[player] = 0;
  if (player != 0) return;
  g_in_hub = true;
  ShopListFrame(ctx, base, true);
  ++g_age[1];
  // The game's own state only, no clock of the PC's. A talk or a scene lets no press through by itself.
  skylanders::run::SellerSight sight;
  sight.in_hub = sight.calm = sight.may_open = true;
  sight.there = g_there;
  sight.players = 1u | (g_age[1] < kGoneAfter ? 2u : 0u);
  if (skylanders::run::SellerFrame(sight).make) {
    g_there = true;  // nothing to make
    REXLOG_INFO("Seller: {}, the hub's own, near the arena", SellerIn(level));
  }
}

}  // namespace swapforcerecomp

// What a press on somebody or something does (see the top). Left out only for the shop keeper in a run with the shop; for
// everything else the game's own function runs as it is.
REX_HOOK_RAW(sub_82A1E278) {
  using namespace swapforcerecomp;
  if (SellerWanted()) {
    const std::string level = skylanders::dev::ArchiveLevel();
    if (IsHub(level) && Pressed(ctx, base, ctx.r3.u32, level)) return;
  }
  __imp__sub_82A1E278(ctx, base);
}
