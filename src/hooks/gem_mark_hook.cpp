// A question mark in the Soul Gems while they bring random Skylanders (skylanders-portal's run_gem_random), and the
// message at the pickup shows the one who joins.
//
// The picture. A Soul Gem's middle is a texture of its own, textures\colormap_soulgems_3d_<model>_11.igz: 128 x 128 DXT1
// with three levels, opaque, upside down (all 32 read from the level archives, 2026-12-24). Every texture the game loads
// is an igImage2 (vtable 822BBAB8): the size at +0x30 and +0x32, the levels at +0x36, its GPU texture's handle at +0x50,
// -1 until the first draw makes it, which sub_825221D0 does (r4 the visual context, r5 the igImage2; its only caller is
// sub_825223E8, the texture attribute's apply). The files give these images no name, so a gem's texture is told by its
// pixels: the CRC-32 of the first level's 0x2000 bytes, as they lie on the disc and in memory (kGems). sub_8250FC70 (r3
// the context, r4 the handle; a leaf that only walks the pool's blocks) gives the texture's record: a D3D texture object
// at +8, whose fetch constant is at record +0x24, where SetTexture (sub_82F5BED0) reads the six words at every draw.
// Those words are all that changes (skylanders-portal gem_mark.h). The record keeps the pixels' own pointer at +0x48,
// and that is what the game frees with the texture (sub_8250FDF8), so the changed words can't free ours.
//
// The game has no picture of a question mark, so it is the one of its title font (game_fonts.cpp), gold on dark blue:
// the two colours of the game's own gem without a Skylander, colormap_soulgemgold_c.
//
// The message. CJuiceBehaviorMajorCollectible fills its texts in sub_82C09F70 (r3 the behaviour, r4 the message, whose
// data at +0x14 holds the collectible's tracker at +0x44; found by the class's fields, its only caller is sub_82C12750).
// For a CSoulGemCollectibleTracker (vtable 820279D4) it takes from the tracker: +0x5C the toy's data, the title (both
// halves' names of a Swapper), +0x48 and +0x4C the ability's names, +0x40 and +0x44 the ability's pictures. While random
// Soul Gems are on, those five are the joining Skylander's own tracker's for the time of that call and the found one's
// again right after it, so the game writes the whole message for the one who joins, in its own language, and nothing
// else changes: the gem that is collected, saved and shown again later is the found one. (A copied pointer lives on: the
// other tracker stays loaded as long as the game runs, and the game counts its own references when it copies one.)
//
// The preview after the message. The same behaviour (its tracker's handle at +0xC4, its page at +0xC0) hears the player's answer
// in sub_82C11DA8 (r3 the behaviour, r4 the event) and asks "Would you like to preview <toy>?" for a Soul Gem, with the dialog
// sub_82BD4180; sub_82C0E720 (r3 the behaviour), called by the answer's delegate sub_82C10788, starts the film (_movieName,
// +0x60). All 32 of this game name a film of their own and all are on the disc, so in these two calls the toy and the film are
// the joining one's as well. The older games' trackers have none and the game doesn't look: then the page is closed instead of
// asking, as sub_82C11DA8 itself does it at 0x82C121D0 for a tracker that is gone.
//
// The trackers: CCollectibleTrackerSystem (+0x1C of the object kept at 0x83132108, as sub_82870F88 gets it) +0x0C its
// data, +8 a list of lists, one of them the Soul Gems': 81 trackers in the order of data\collectibletrackers.igx, this
// game's 32 first (where_hook.cpp kGemOrder, the order the save's bits have), then the older games' (kOlder). An
// igObjectList has its count at +8 and its items' pointers at +0x14. The older ones have no ability of their own there,
// so the message has the name only. Every step is checked, and with any doubt the game's own message stays.
//
// From the code and the disc's files, not seen in a running game yet: the message part and the CRC of a loaded texture.

#include "hooks/gem_mark_hook.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

#include "hooks/where_hook.h"
#include "portal/gem_picture.h"
#include "portal/run_logic.h"
#include "portal/save_medals.h"
#include "portal_rex/gem_mark.h"
#include "portal_rex/portal_menu.h"
#include "portal_rex/run_rules.h"

extern "C" void __imp__sub_825221D0(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82C09F70(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82C11DA8(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82C0E720(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82BD4180(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void sub_8250FC70(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void sub_828570B8(PPCContext& __restrict ctx, uint8_t* base);  // the menus
extern "C" void sub_82BD21C0(PPCContext& __restrict ctx, uint8_t* base);  // closes a page: r3 the menus, r4 the page's project

namespace {

// The gems' textures by the CRC-32 of their first level; the names are the files' ("deepdig" is the Miner).
struct Gem {
  uint32_t crc;
  const char* model;
};
constexpr Gem kGems[] = {
    {0x3CED4D6C, "aviator"},   {0x9D242251, "beetree"},    {0x989695C4, "catgryphon"}, {0x67CC2564, "cowboy"},
    {0x968E3A9F, "dabomb"},    {0x4D1EC383, "deepdig"},    {0x99D0F68B, "dunebug"},    {0xC39239B7, "eelgirl"},
    {0x2A55A899, "fangirl"},   {0xD779414F, "firekight"},  {0xAF9A4F70, "firework"},   {0xC4223225, "fortune"},
    {0xDF1F8342, "freeze"},    {0x36015139, "fryno"},      {0x97A1BEF0, "gorilla"},    {0xF9D867FD, "lockjaw"},
    {0xF5453812, "magnet"},    {0xA986AC1A, "ninja"},      {0x739C874D, "panther"},    {0x3274E6DC, "pirate"},
    {0x5027F40C, "puffer"},    {0x0D3EAA39, "reaper"},     {0x73B24CCC, "scorpion"},   {0xA81F1C8B, "shaman"},
    {0x0C3FD245, "spyder"},    {0xF0C27802, "statue"},     {0x4A9BC8CE, "stormbird"},  {0x3E626429, "sungirl"},
    {0x9752EAB2, "swordfish"}, {0xB28C16E7, "topsyderby"}, {0xE3431056, "vampire"},    {0x164D5E59, "windup"}};
constexpr uint32_t kSide = 128;
constexpr uint32_t kLevels = 3;
constexpr uint32_t kFirstLevel = kSide / 4 * kSide / 4 * 8;  // DXT1
constexpr uint32_t kDxt1 = 0x12;                             // the fetch constant's format

constexpr uint32_t kImageWidth = 0x30;  // in an igImage2, 16 bits each
constexpr uint32_t kImageHeight = 0x32;
constexpr uint32_t kImageLevels = 0x36;
constexpr uint32_t kImageHandle = 0x50;
constexpr uint32_t kRecordFetch = 0x24;  // the fetch constant in a texture's record

// The older games' places in the Soul Gem list, after this game's 32.
constexpr std::string_view kOlder[] = {
    "Bash",        "Boomer",      "Bouncer",      "Camo",         "Chill",       "ChopChop",  "Crusher",
    "Cynder",      "DarkSpyro",   "DinoRang",     "DoubleTrouble", "DrillSergeant", "Drobot",  "Eruptor",
    "EyeBrawl",    "Flameslinger", "Flashwing",   "FrightRider",  "GhostRoaster", "GillGrunt", "Hex",
    "HotDog",      "HotHead",     "Ignitor",      "JetVac",       "LightningRod", "Ninjini",  "PopFizz",
    "PrismBreak",  "Shroomboom",  "SlamBam",      "SonicBoom",    "Sprocket",    "Spyro",     "StealthElf",
    "StumpSmash",  "Sunburn",     "Swarm",        "Terrafin",     "Thumpback",   "TreeRex",   "TriggerHappy",
    "Voodood",     "Warnado",     "WhamShell",    "Whirlwind",    "WreckingBall", "Zap",      "Zook"};
constexpr uint32_t kOwnGems = 32;
constexpr uint32_t kAllGems = kOwnGems + uint32_t(std::size(kOlder));
static_assert(kAllGems == 81);

std::atomic<uint32_t> g_context{0};  // the visual context, from the last texture the game made

constexpr uint32_t kGemTracker = 0x820279D4;     // vtable
constexpr uint32_t kSystemsHolder = 0x83132108;  // the object with the tracker system at +0x1C
constexpr uint32_t kToyData = 0x5C;              // in a tracker
constexpr uint32_t kFilm = 0x60;
constexpr std::array<uint32_t, 5> kShown = {0x40, 0x44, 0x48, 0x4C, kToyData};
constexpr std::array<uint32_t, 2> kPreview = {kToyData, kFilm};
constexpr uint32_t kBehaviorPage = 0xC0, kBehaviorTracker = 0xC4;
constexpr uint32_t kUnresolved = 0x03000000;  // a handle that has no object at +0x14 (yet)

uint32_t Word(const uint8_t* base, uint32_t address) { return rex::memory::load_and_swap<uint32_t>(base + address); }
void PutWord(uint8_t* base, uint32_t address, uint32_t value) {
  rex::memory::store_and_swap<uint32_t>(base + address, value);
}
bool GuestPointer(uint32_t v) { return v >= 0x40000000 && v < 0xC0000000 && !(v & 3); }

// The found tracker's fields are the joiner's as long as this lives.
template <size_t N>
class Lent {
 public:
  Lent(uint8_t* base, uint32_t found, uint32_t joiner, const std::array<uint32_t, N>& fields)
      : base_(base), found_(found), fields_(fields) {
    for (size_t i = 0; i < N; ++i) {
      own_[i] = Word(base, found + fields[i]);
      PutWord(base, found + fields[i], Word(base, joiner + fields[i]));
    }
  }
  ~Lent() {
    for (size_t i = 0; i < N; ++i) PutWord(base_, found_ + fields_[i], own_[i]);
  }
  Lent(const Lent&) = delete;
  Lent& operator=(const Lent&) = delete;

 private:
  uint8_t* base_;
  uint32_t found_;
  const std::array<uint32_t, N>& fields_;
  std::array<uint32_t, N> own_;
};

// The last message's trackers, 0: the game's own message. On the game's thread.
struct Named {
  uint32_t found = 0, joiner = 0;
} g_named;
uint32_t g_no_question = 0;  // the behaviour whose question would be about somebody without a film

// Whether the message before was one of ours and this behaviour is still at its gem.
bool NamedHere(const uint8_t* base, uint32_t behavior) {
  if (!g_named.joiner || !skylanders::run::GemsAreRandom()) return false;
  const uint32_t handle = Word(base, behavior + kBehaviorTracker);
  return GuestPointer(handle) && !(Word(base, handle) & kUnresolved) && Word(base, handle + 0x14) == g_named.found;
}

bool HasFilm(const uint8_t* base, uint32_t tracker) {
  const uint32_t name = Word(base, tracker + kFilm) & ~1u;  // the lowest bit may be a tag
  return name >= 0x40000000 && name < 0xC0000000 && base[name];
}

// The game's list of Soul Gem trackers: the address of its pointers, 0 when it isn't there as expected.
uint32_t GemTrackers(const uint8_t* base) {
  uint32_t at = Word(base, kSystemsHolder);
  for (const uint32_t field : {0x1Cu, 0x0Cu, 0x08u}) {
    if (!GuestPointer(at)) return 0;
    at = Word(base, at + field);
  }
  if (!GuestPointer(at)) return 0;
  const uint32_t lists = Word(base, at + 8), items = Word(base, at + 0x14);
  if (lists > 64 || !GuestPointer(items)) return 0;
  for (uint32_t i = 0; i < lists; ++i) {
    const uint32_t list = Word(base, items + 4 * i);
    if (!GuestPointer(list) || Word(base, list + 8) != kAllGems) continue;
    const uint32_t trackers = Word(base, list + 0x14);
    if (!GuestPointer(trackers)) continue;
    bool all = true;
    for (uint32_t k = 0; all && k < kAllGems; ++k) {
      const uint32_t tracker = Word(base, trackers + 4 * k);
      all = GuestPointer(tracker) && Word(base, tracker) == kGemTracker;
    }
    if (all) return trackers;
  }
  return 0;
}

// The tracker of the one who joins from the gem of `found`, 0 to leave the message as it is.
uint32_t JoinerTracker(const uint8_t* base, uint32_t found) {
  const uint32_t trackers = GemTrackers(base);
  if (!trackers) {
    REXLOG_WARN("Soul Gem mark: the game's list of Soul Gems isn't as expected, its message stays");
    return 0;
  }
  uint32_t place = 0;
  while (place < kOwnGems && Word(base, trackers + 4 * place) != found) ++place;
  if (place == kOwnGems) return 0;
  const std::string gem = swapforcerecomp::SoulGemAt(place);
  const std::string joins = skylanders::GemJoiner(gem);
  const std::string key = skylanders::portal::run::NameKey(joins);
  if (key.empty() || key == skylanders::portal::run::NameKey(gem)) return 0;
  for (uint32_t i = 0; i < kAllGems; ++i) {
    const std::string name = i < kOwnGems ? swapforcerecomp::SoulGemAt(i) : std::string(kOlder[i - kOwnGems]);
    if (skylanders::portal::run::NameKey(name) != key) continue;
    const uint32_t tracker = Word(base, trackers + 4 * i);
    // The toy's data must be loaded: its handle resolved, as the game asks (sub_8299C9A0).
    const uint32_t handle = Word(base, tracker + kToyData);
    if (!GuestPointer(handle) || (Word(base, handle) & kUnresolved) || !GuestPointer(Word(base, handle + 0x14))) break;
    REXLOG_INFO("Soul Gem mark: the message for {}'s gem shows {}", gem, joins);
    return tracker;
  }
  REXLOG_WARN("Soul Gem mark: nothing of {} loaded, the message for {}'s gem stays", joins, gem);
  return 0;
}

}  // namespace

namespace swapforcerecomp {

uint32_t GemTrackerOf(const uint8_t* base, const std::string& skylander) {
  const uint32_t trackers = GemTrackers(base);
  const std::string key = skylanders::portal::run::NameKey(skylander);
  if (!trackers || key.empty()) return 0;
  for (uint32_t i = 0; i < kAllGems; ++i) {
    const std::string name = i < kOwnGems ? SoulGemAt(i) : std::string(kOlder[i - kOwnGems]);
    if (skylanders::portal::run::NameKey(name) == key) return Word(base, trackers + 4 * i);
  }
  return 0;
}

uint32_t TextureFetchOf(PPCContext& ctx, uint8_t* base, uint32_t image) {
  const uint32_t handle = Word(base, image + kImageHandle), context = g_context.load();
  if (!context || handle == 0xFFFFFFFF) return 0;
  PPCContext call = ctx;
  call.r1.u64 = ctx.r1.u64 - 512;
  call.r3.u64 = context;
  call.r4.u64 = handle;
  sub_8250FC70(call, base);
  return call.r3.u32 ? call.r3.u32 + kRecordFetch : 0;
}

void InstallGemMark(const skylanders::GameFonts& fonts) {
  constexpr std::array<uint8_t, 3> kGold = {219, 217, 137}, kBlue = {33, 40, 74};
  if (!fonts.title) return;
  for (const skylanders::GameFontGlyph& glyph : fonts.title->glyphs) {
    if (glyph.codepoint != '?' || glyph.page < 0 || size_t(glyph.page) >= fonts.title->pages.size()) continue;
    const skylanders::GameFontPage& page = fonts.title->pages[size_t(glyph.page)];
    std::vector<uint8_t> mark = skylanders::portal::ShapePicture(page.alpha, page.width, glyph.x, glyph.y, glyph.width,
                                                                 glyph.height, int(kSide), 0.72f, kGold, kBlue);
    // Seen mirrored on both faces of the gem otherwise (Wind-Up's gem, 2026-12-25).
    skylanders::portal::FlipColumns(mark, int(kSide));
    skylanders::SetGemQuestionMark(int(kSide), int(kSide), std::move(mark));
    return;
  }
  REXLOG_WARN("Soul Gem mark: the title font has no question mark, the gems keep their portraits");
}

void GemMarkFrame(uint8_t* base) {
  skylanders::GemMarkFrame(base);
  // Asked all the time while the switch is on, so the answer is there when a gem is taken.
  if (skylanders::run::GemsAreRandom()) skylanders::GemJoiner({});
}

}  // namespace swapforcerecomp

// The game makes a picture's GPU texture (at its first draw).
REX_HOOK_RAW(sub_825221D0) {
  const uint32_t context = ctx.r4.u32, image = ctx.r5.u32;
  g_context = context;
  const bool made_before = Word(base, image + kImageHandle) != 0xFFFFFFFF;
  __imp__sub_825221D0(ctx, base);
  const uint32_t handle = Word(base, image + kImageHandle);
  const auto half = [&](uint32_t field) { return rex::memory::load_and_swap<uint16_t>(base + image + field); };
  if (made_before || handle == 0xFFFFFFFF || half(kImageWidth) != kSide || half(kImageHeight) != kSide ||
      half(kImageLevels) != kLevels) {
    return;
  }
  PPCContext call = ctx;  // its own registers: the game's code goes on with what sub_825221D0 left
  call.r3.u64 = context;
  call.r4.u64 = handle;
  sub_8250FC70(call, base);
  const uint32_t record = call.r3.u32;
  if (!record) return;
  // The pixels where the GPU reads them.
  const uint32_t w0 = Word(base, record + kRecordFetch), w1 = Word(base, record + kRecordFetch + 4);
  if ((w0 & 3) != 2 || (w1 & 0x3F) != kDxt1 || !(w1 & 0x1FFFF000u)) return;
  const uint8_t* pixels = rex::system::kernel_state()->memory()->TranslatePhysical(w1 & 0x1FFFF000u);
  const uint32_t crc =
      skylanders::portal::NameCrc32(std::string_view(reinterpret_cast<const char*>(pixels), kFirstLevel));
  for (const Gem& gem : kGems) {
    if (gem.crc == crc) skylanders::GemTextureMade(base, record + kRecordFetch, kSide, kSide, gem.model);
  }
}

// The game fills the message for a found collectible.
REX_HOOK_RAW(sub_82C09F70) {
  uint32_t found = 0, joiner = 0;
  if (skylanders::run::GemsAreRandom()) {
    const uint32_t data = GuestPointer(ctx.r4.u32) ? Word(base, ctx.r4.u32 + 0x14) : 0;
    found = GuestPointer(data) ? Word(base, data + 0x44) : 0;
    if (GuestPointer(found) && Word(base, found) == kGemTracker) joiner = JoinerTracker(base, found);
  }
  g_named = {joiner ? found : 0, joiner};
  if (!joiner) {
    __imp__sub_82C09F70(ctx, base);
    return;
  }
  const Lent lent(base, found, joiner, kShown);
  __imp__sub_82C09F70(ctx, base);
}

// The answer to the message, the question after it.
REX_HOOK_RAW(sub_82C11DA8) {
  if (!NamedHere(base, ctx.r3.u32)) return __imp__sub_82C11DA8(ctx, base);
  if (!HasFilm(base, g_named.joiner)) {
    g_no_question = ctx.r3.u32;
    __imp__sub_82C11DA8(ctx, base);
    g_no_question = 0;
    return;
  }
  const Lent lent(base, g_named.found, g_named.joiner, kPreview);
  __imp__sub_82C11DA8(ctx, base);
}

// "Yes": the film.
REX_HOOK_RAW(sub_82C0E720) {
  if (!NamedHere(base, ctx.r3.u32) || !HasFilm(base, g_named.joiner)) return __imp__sub_82C0E720(ctx, base);
  const Lent lent(base, g_named.found, g_named.joiner, kPreview);
  __imp__sub_82C0E720(ctx, base);
}

// A dialog with a question; five of the menus' functions open one. Nothing uses what it returns in sub_82C11DA8.
REX_HOOK_RAW(sub_82BD4180) {
  if (!g_no_question) return __imp__sub_82BD4180(ctx, base);
  const uint32_t project = Word(base, Word(base, g_no_question + kBehaviorPage) + 0x14);
  REXLOG_INFO("Soul Gem mark: who joins has no film here, no question about a preview");
  sub_828570B8(ctx, base);
  ctx.r4.u64 = project;
  sub_82BD21C0(ctx, base);
}
