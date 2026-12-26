// Where the player is, for problem reports (skylanders-portal dev/where.h).
//
// The level: the level archive the game opened last (rom\archives: tutorial_a/b, Cloudbreak;
// town_state1-13, Woodburrow as the story goes on; verdant1, outlands01/02, winterkeep02,
// finale01, fg1-4, ww1-4, brn1-4; their sound banks, cutscenes and figure parts are other
// archives).
//
// The player: CPlayerJumpComponent's stuck-falling check, sub_82A4A828, runs once a frame for every
// player (stuck_falling_hook.cpp has a midasm hook at its entry). The component's +12 is a handle to
// its entity, resolved as sub_82A12CD8 does when the handle's first word has none of the bits
// 0x03000000 (its +20; otherwise it goes through a lock, and that frame is left out); the entity's
// +40, +44, +48 are its position (sub_82988E28). Found 2026-10-29; the first player checked of
// those seen in the last half second is player 1 (ReportPlayerFrame).

#include "hooks/where_hook.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <regex>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#include "dev/where.h"
#include "hooks/seller_hook.h"
#include "hooks/gem_mark_hook.h"
#include "portal_rex/player_places.h"
#include "portal/vv_save.h"
#include "portal_rex/portal_menu.h"
#include "portal_rex/run_rules.h"
#include "portal_rex/soul_gems.h"

namespace {

uint32_t Load32(uint8_t* base, uint32_t address) { return rex::memory::load_and_swap<uint32_t>(base + address); }
float LoadFloat(uint8_t* base, uint32_t address) { return rex::memory::load_and_swap<float>(base + address); }
bool GuestPointer(uint32_t v) { return v >= 0x40000000 && v < 0xC0000000; }

// "D:\archives\town_state5.pak" -> "town_state5"; "" for any other file.
std::string LevelOfArchive(std::string_view path) {
  static const std::regex level(
      R"((?:^|[\\/])((?:tutorial_[ab]|town_state\d+|verdant\d+|outlands\d+|winterkeep\d+|finale\d+|fg\d|ww\d|brn\d))\.pak$)",
      std::regex::icase);
  std::cmatch m;
  if (!std::regex_search(path.data(), path.data() + path.size(), m, level)) return {};
  return m[1].str();
}

// The Soul Gem movies (skylanders-portal soul_gems.h): archives\Soul_Gem_<name>_Mix_360.bk2, one
// per Skylander, by the game's own short names (its champ_s13_<name> / champ_l13_<name> sound
// banks). toydata.pak names the variants of seven (BeeTree "Jolly Bumble Blast", Dabomb "Kickoff
// CountDown", Fangirl "Enchanted Star Strike", Lockjaw "Dark Slobber Tooth", Reaper "Legendary Grim
// Creeper", Shaman "Legendary Zoo Lou", Windup "VVind-up"); the others by what each Skylander is
// (Aviator the flying ace Boom Jet, Fireworks the dragon-dance Fire Kraken, FireKnight the armoured
// Blast Zone): to be checked with a figure run. An unknown one is logged by its short name.
std::string SoulGemOf(std::string_view path) {
  static const std::pair<std::string_view, std::string_view> kNames[] = {
      {"Aviator", "Boom Jet"},        {"BeeTree", "Bumble Blast"},   {"CatGryphon", "Scratch"},
      {"Cowboy", "Rattle Shake"},     {"DaBomb", "Countdown"},       {"DuneBug", "Dune Bug"},
      {"EelGirl", "Punk Shock"},      {"Fangirl", "Star Strike"},    {"FireKnight", "Blast Zone"},
      {"Fireworks", "Fire Kraken"},   {"Fortune", "Hoot Loop"},      {"Freeze", "Freeze Blade"},
      {"Fryno", "Fryno"},             {"Gorilla", "Grilla Drilla"},  {"Lockjaw", "Slobber Tooth"},
      {"Magnet", "Magna Charge"},     {"Miner", "Rubble Rouser"},    {"Ninja", "Stink Bomb"},
      {"Ninjini", "Ninjini"},         {"Panther", "Trap Shadow"},    {"Pirate", "Wash Buckler"},
      {"Puffer", "Pop Thorn"},        {"Reaper", "Grim Creeper"},    {"Scorpion", "Scorp"},
      {"Shaman", "Zoo Lou"},          {"Spyder", "Spy Rise"},        {"Statue", "Doom Stone"},
      {"Stormbird", "Free Ranger"},   {"Sungirl", "Smolderdash"},    {"SwordFish", "Rip Tide"},
      {"TopsyDerby", "Roller Brawl"}, {"Vampire", "Night Shift"},    {"Windup", "Wind-Up"}};
  std::string_view name = skylanders::AfterPrefix(skylanders::FileStem(path, ".bk2"), "Soul_Gem_");
  if (name.empty()) return {};
  name = name.substr(0, name.find("_Mix"));
  for (const auto& [internal, skylander] : kNames) {
    if (skylanders::SameName(name, internal)) return std::string(skylander);
  }
  return std::string(name);
}

// Story levels finished the first time, from the slot saves (Core of Light #71, portal/vv_save.h): a
// zone's _storyModeHighestDifficulty goes from -1 to the difficulty when its level is finished the
// first time. Swap Force keeps it in the CZoneInfoSave itself (field 3).
// Found 2026-11-17 in copies of the owner's saves before and after their first levels; the field names
// from the game's meta objects (debug kit). Reads only.
constexpr size_t kFinishedField = 3;
// The story levels the run spreads the locked Skylanders over (the zones' last path part):
// the 17 chapters, one zone each (tutorial_a is the start of the first: the owner's save after the
// tutorial has only tutorial_b finished).
const std::vector<std::string> kStoryLevels = {
    "tutorial_b", "ww1", "ww2", "ww3", "ww4", "brn1", "brn2", "brn3", "brn4", "fg1", "fg3", "fg4",
    "winterkeep02", "verdant1", "outlands01", "outlands02", "finale01",
};
// Zones that count when finished but aren't in that list (none in this game).
const std::vector<std::string> kAlsoLevels = {};

std::filesystem::path g_user_data;  // set before the game runs

// The slot saves: <user data>\<profile>\415608E9\00000001\<slot>\<slot>.xsg (not the options file).
// Runs on the lib's watcher thread: nothing here may throw (a range-for's ++ on a directory_iterator does when the
// walk fails), so increment(ec).
std::vector<std::filesystem::path> SlotFiles() {
  std::vector<std::filesystem::path> out;
  std::error_code ec;
  for (std::filesystem::directory_iterator profile(g_user_data, ec), end; !ec && profile != end;
       profile.increment(ec)) {
    std::error_code ec2;
    for (std::filesystem::directory_iterator slot(profile->path() / "415608E9" / "00000001", ec2), send;
         !ec2 && slot != send; slot.increment(ec2)) {
      const std::string name = slot->path().filename().string();
      if (name.find("OPTIONS") != std::string::npos) continue;
      const auto file = slot->path() / (name + ".xsg");
      std::error_code ec3;
      if (std::filesystem::is_regular_file(file, ec3)) out.push_back(file);
    }
  }
  return out;
}

// Soul Gems from the slot save (2026-11-18): the game saves the slot right after a pickup (no preview
// question in this game, so the Soul Gem movies don't come), and the gem is one bit of the slot's
// collectible trackers (portal/vv_save.h ReadVvTrackerBits): Soul Gem k of the game's SoulGems tracker
// list (permanent.pak, data\collectibletrackers.igx) is bit 581 + k. Found with two scripted pickups on
// copies of the owner's save (Wind-Up's gem in brn1: bit 612, place 31; Grilla Drilla's: 587, place 6);
// the owner's own slot has 605 (place 24, Pop Thorn, from the first level). Places 0-31 are this game's
// 32 Skylanders with a Soul Gem, in the list's order; the list's later places (the older games'
// Skylanders) are left out. Reads only.
constexpr uint32_t kGemFirstBit = 581;
const std::vector<std::string_view> kGemOrder = {
    "Aviator", "Cowboy", "FireKnight", "Fireworks", "Fortune", "Freeze",   "Gorilla",    "Magnet",
    "Miner",   "Ninja",  "Panther",    "Pirate",    "Spyder",  "Statue",   "Stormbird",  "Vampire",
    "BeeTree", "CatGryphon", "DaBomb", "DuneBug",  "EelGirl", "Fangirl",  "Fryno",      "Lockjaw",
    "Puffer",  "Reaper", "Scorpion",   "Shaman",    "Sungirl", "Swordfish", "TopsyDerby", "Windup",
};

bool StoryLevel(const std::string& zone) {
  return std::find(kStoryLevels.begin(), kStoryLevels.end(), zone) != kStoryLevels.end() ||
         std::find(kAlsoLevels.begin(), kAlsoLevels.end(), zone) != kAlsoLevels.end();
}

// The level whose end the game itself has just reported (sub_82A280E8 below), so the save's report of the same end stays quiet.
std::mutex g_ended_mutex;
std::string g_ended;

bool JustEnded(const std::string& zone) {
  std::lock_guard lock(g_ended_mutex);
  if (g_ended != zone) return false;
  g_ended.clear();
  return true;
}

// The story levels finished between two versions of a slot save, told to the run, and the Soul Gems
// found between them (the run's names, as the Soul Gem movies give them).
std::vector<std::string> SaveFinds(std::span<const uint8_t> before, std::span<const uint8_t> after) {
  for (const std::string& zone : skylanders::portal::VvZonesFinished(before, after, kFinishedField)) {
    const bool story = StoryLevel(zone);
    REXLOG_INFO("Level finished (the save): {}{}", zone, story ? "" : " (not a story level)");
    if (story && !JustEnded(zone)) skylanders::LevelFinished(zone);
  }
  std::vector<std::string> gems;
  for (const uint32_t place :
       skylanders::portal::VvTrackerBitsNew(before, after, kGemFirstBit, uint32_t(kGemOrder.size()))) {
    // The movie name's form ("Soul_Gem_<internal>_Mix_360.bk2") so SoulGemOf names it as the movies do.
    std::string name = SoulGemOf("Soul_Gem_" + std::string(kGemOrder[place]) + "_Mix_360.bk2");
    REXLOG_INFO("Soul Gem found (the save): {}", name);
    gems.push_back(std::move(name));
  }
  return gems;
}

// The game's Soul Gem Skylanders and the ones a slot holds, with no side effects, for Core of Light's overview
// (skylanders-portal CacheSoulGems, CoL #214): the same bits as SaveFinds, against nothing.
std::string GemName(size_t place) { return SoulGemOf("Soul_Gem_" + std::string(kGemOrder[place]) + "_Mix_360.bk2"); }
std::vector<std::string> AllGems() {
  std::vector<std::string> out;
  for (size_t place = 0; place < kGemOrder.size(); ++place) out.push_back(GemName(place));
  return out;
}
std::optional<std::vector<std::string>> GemsInSave(const std::filesystem::path&, std::span<const uint8_t> slot) {
  std::vector<std::string> out;
  for (const uint32_t place :
       skylanders::portal::VvTrackerBitsNew({}, slot, kGemFirstBit, uint32_t(kGemOrder.size()))) {
    out.push_back(GemName(place));
  }
  return out;
}

}  // namespace

namespace swapforcerecomp {

std::string SoulGemAt(size_t place) { return place < kGemOrder.size() ? GemName(place) : std::string(); }

void InstallWhere(const std::filesystem::path& user_data_root) {
  skylanders::dev::WatchLevelArchives(&LevelOfArchive);
  skylanders::WatchSoulGems(&SoulGemOf);
  g_user_data = user_data_root;
  skylanders::run::SetStoryLevels(kStoryLevels);
  // Core of Light's Soul Gem overview reads this file beside the SDK's achievements\ (CoL #214).
  skylanders::CacheSoulGems(user_data_root / "soul_gems" / "415608E9.txt", AllGems(), &GemsInSave);
  skylanders::WatchSoulGemSaves(&SlotFiles, &SaveFinds);
}

}  // namespace swapforcerecomp

// A level's end, every time (Core of Light #263): the save above only shows a level's first finish, so a run on a save that has
// the level already never got its reward. sub_82A280E8 is the game's handler for COpenResultsScreenMessage (registered in
// sub_82A2EF20, the class at 0x831303A4): it makes the results screen's message and sends CLevelCompleteMessage. Found 2026-12-23
// by who sends that message. Only looks, then the game's own code runs.
extern "C" void __imp__sub_82A280E8(PPCContext& __restrict ctx, uint8_t* base);

REX_HOOK_RAW(sub_82A280E8) {
  std::string level = skylanders::dev::CurrentLevel();
  const bool story = StoryLevel(level);
  REXLOG_INFO("Level finished: {}{}", level, story ? "" : " (not a story level)");
  if (story) {
    skylanders::LevelFinished(level);
    std::lock_guard lock(g_ended_mutex);
    g_ended = std::move(level);
  }
  __imp__sub_82A280E8(ctx, base);
}

// The swap wheel over the Skylander (player_place_hook.cpp, Core of Light #280): a point over his head, about his height above
// the place at his feet.
constexpr float kOverHead = 150.0f;

extern "C" void __imp__sub_82A4A828(PPCContext& __restrict ctx, uint8_t* base);

REX_HOOK_RAW(sub_82A4A828) {
  // Random Soul Gems (run_gem_random): the question mark in the gems (gem_mark_hook.cpp).
  swapforcerecomp::GemMarkFrame(base);
  const uint32_t component = ctx.r3.u32;
  const uint32_t handle = GuestPointer(component) ? Load32(base, component + 12) : 0;
  if (GuestPointer(handle) && !(Load32(base, handle) & 0x03000000)) {
    const uint32_t entity = Load32(base, handle + 20);
    if (GuestPointer(entity)) {
      skylanders::dev::ReportPlayerFrame(component, LoadFloat(base, entity + 40), LoadFloat(base, entity + 44),
                                         LoadFloat(base, entity + 48), false);
      // The shop character in the hub (seller_hook.cpp), only in a run that has him; the first call without one tells it so.
      static bool seller = false;
      if (swapforcerecomp::SellerWanted() || seller) {
        seller = swapforcerecomp::SellerWanted();
        swapforcerecomp::SellerFrame(ctx, base, skylanders::dev::ArchiveLevel(), Load32(base, entity + 1032));
      }
      // +1032 is the player's number (sub_829A0F48 compares it with the players' list): 0 player 1, 1 player 2.
      if (skylanders::PlayerPlacesWanted()) {
        skylanders::NotePlayerPlace(Load32(base, entity + 1032), LoadFloat(base, entity + 40), LoadFloat(base, entity + 44),
                                    LoadFloat(base, entity + 48) + kOverHead);
      }
    }
  }
#if defined(SKYLANDERS_DEVKIT)
  // The developer kit (a private test build only) does its per-player work here as well.
  DevKitPlayerCheck(ctx, base);
#endif
  __imp__sub_82A4A828(ctx, base);
}

// The same level once more, for what a run counts per level.
//
// sub_829C9528 (r3 the level manager, r4 the new map's path) is the one way to another map: "Restart" in the pause menu and
// after everybody fell, a level's end and the way to the title all send the game's command "loadmap <path>" (sub_8298C628), whose
// handler sub_82C33198 comes here through sub_829C95F0. The manager's +2552 is the loaded map's file id, which sub_829A5438
// replaces in here, so the same id before and after is the same map (the game compares these ids itself). A respawn at a
// checkpoint, a swap, a join and a fall load no map. Found 2026-12-26 from the callers of sub_829E6C68, where the game forgets
// which toys were used. Only looks, before and after the game's own code.
namespace {

// The level begins once more: a new visit for the library (dev::LevelVisits), as after a level change, so what a run counts per
// level (who fell, the team) starts over. The library counts another level's name only, so the level is left and entered again
// here, in one go on the game's thread. Before the first level there is nothing to count.
void CountLevelAgain(const char* why) {
  const std::string level = skylanders::dev::CurrentLevel();
  if (level.empty()) return;
  skylanders::dev::ReportPlace("Level start", false, 0, 0, 0);
  skylanders::dev::ReportPlace(level, false, 0, 0, 0);
  REXLOG_INFO("Level start: {} counts anew, {} (visit {})", level, why, skylanders::dev::LevelVisits());
}

// "wildwoods/ww1/ww1" -> "ww1", in lower case.
std::string LastPart(std::string_view map) {
  const size_t cut = map.find_last_of("/\\");
  std::string out(cut == std::string_view::npos ? map : map.substr(cut + 1));
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') c = char(c + 32);
  }
  return out;
}

// A map was loaded. Two loads count as a new start: the level's own map once more, and the main menu's (the title reports no
// level, so the same level after it wouldn't be a new one by name). Not another map: the library sees a new level by its name.
// A swap zone is a map of its own in the middle of a level, there and back, and is no new start.
void NoteMapLoad(std::string_view map, bool same) {
  const std::string name = LastPart(map);
  if (name.empty()) return;
  const std::string level = skylanders::dev::CurrentLevel();
  REXLOG_INFO("Level start: map {} loaded{}, the level was {}", name, same ? " again" : "", level.empty() ? "none" : level);
  if (name == "mainmenubackground") {
    CountLevelAgain("left for the title");
  } else if (same && name == LastPart(level)) {
    CountLevelAgain("the same map once more");
  }
}

}  // namespace

extern "C" void __imp__sub_829C9528(PPCContext& __restrict ctx, uint8_t* base);

REX_HOOK_RAW(sub_829C9528) {
  const uint32_t manager = ctx.r3.u32;
  std::string map;
  if (ctx.r4.u32) {
    const char* text = reinterpret_cast<const char*>(base + ctx.r4.u32);
    map.assign(text, strnlen(text, 128));  // the game's own buffer for it has 128
  }
  const uint32_t before = Load32(base, manager + 2552);
  __imp__sub_829C9528(ctx, base);
  NoteMapLoad(map, before != 0 && Load32(base, manager + 2552) == before);
}
