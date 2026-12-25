#pragma once

// A question mark in the Soul Gems while they bring random Skylanders (gem_mark_hook.cpp).

#include <cstdint>
#include <string>

#include <rex/ppc/context.h>

#include "portal_rex/game_font.h"

namespace swapforcerecomp {

// The question mark, from the game's own title font. Before the game runs.
void InstallGemMark(const skylanders::GameFonts& fonts);

// Once a frame on the game's thread, in a level (where_hook.cpp).
void GemMarkFrame(uint8_t* base);

// The tracker of that Skylander's Soul Gem in the collection, 0 when there is none (shop_list_hook.cpp).
uint32_t GemTrackerOf(const uint8_t* base, const std::string& skylander);

// The fetch constant of a picture's GPU texture (`image`: an igImage2), 0 as long as it hasn't been drawn. The game's thread.
uint32_t TextureFetchOf(PPCContext& ctx, uint8_t* base, uint32_t image);

}  // namespace swapforcerecomp
