// Where the player is, for problem reports: the level and player 1's position (where_hook.cpp).

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include <rex/ppc/context.h>

namespace swapforcerecomp {

// Names the level after the level archive the game opened last (skylanders-portal dev/where.h).
// Also watches the slot saves under `user_data_root` for story levels finished the first time (the
// Soul Gem run, Core of Light #71).
void InstallWhere(const std::filesystem::path& user_data_root);

// The Skylander of the Soul Gem at `place` (0 to 31) of the game's own list of Soul Gems.
std::string SoulGemAt(size_t place);

}  // namespace swapforcerecomp

#if defined(SKYLANDERS_DEVKIT)
// The developer kit's per-player work (a private test build only), from where_hook.cpp's hook.
void DevKitPlayerCheck(PPCContext& ctx, uint8_t* base);
#endif
