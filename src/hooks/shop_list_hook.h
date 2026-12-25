// The run's shop in the game's own menu, "Tuk's Emporium" (shop_list_hook.cpp), only in a Soul Gem run with the shop character.
// On the game's thread.

#pragma once

#include <cstdint>

#include <rex/ppc/context.h>

namespace swapforcerecomp {

// The press of `player` (0 to 3) on the shop character `interaction`, visit `visit` of the library's: opens the game's shop with
// the Soul Gems of the run. False when it can't, then the page of our own is the shop.
bool ShopListOpens(PPCContext& ctx, uint8_t* base, uint32_t interaction, uint32_t player, uint32_t visit);

// Once a frame (seller_hook.cpp); `hub`: the hub is there.
void ShopListFrame(PPCContext& ctx, uint8_t* base, bool hub);

}  // namespace swapforcerecomp
