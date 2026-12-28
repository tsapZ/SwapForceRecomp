// The free camera's place in this game (free_camera_hook.cpp).
#pragma once

#include <cstdint>

#include <rex/ppc/context.h>

namespace swapforcerecomp {

// Player 1's Skylander, at its feet (where_hook.cpp, on the game's thread).
void NoteCameraPlayer(float x, float y, float z);

// The renderer's set-up of a frame begins and ends (photo_mode_hook.cpp, which has the hooks on the renderer and on the
// camera's four answers): in between those are the free camera's while it is on. Each is called right after the game's
// own code: `out` has the game's answer, the angle across is in f1.
void BeginFreeCamera();
void EndFreeCamera();
void FreeCameraAcross(PPCContext& ctx, uint8_t* base, uint32_t camera);
void FreeCameraView(uint8_t* base, uint32_t out);
void FreeCameraForward(uint8_t* base, uint32_t out);
void FreeCameraUp(uint8_t* base, uint32_t out);

}  // namespace swapforcerecomp
