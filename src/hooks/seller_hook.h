// The shop character in the hub (seller_hook.cpp): only in a Soul Gem run with the shop, behind run_seller, off by default.
// On the game's thread.

#pragma once

#include <cstdint>
#include <string>

#include <rex/ppc/context.h>

namespace swapforcerecomp {

// Once a frame for every player (where_hook.cpp, sub_82A4A828): the level and the player's number, 0 for player 1.
void SellerFrame(PPCContext& ctx, uint8_t* base, const std::string& level, uint32_t player);

// Whether there is a run that has him (three settings, nothing else).
bool SellerWanted();

}  // namespace swapforcerecomp
