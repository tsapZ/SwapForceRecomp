// Where the Skylanders are in the picture, for the swap wheel over them (Core of Light #280; skylanders-portal
// portal_rex/player_places.h): the camera here, the players' positions in where_hook.cpp.
//
// sub_82B992A8 sets the scene's igRenderCamera up once a frame (ultrawide_hook.cpp), r4 the camera: _viewMatrix at +0x70,
// _projectionMatrix at +0xB0. Read after it ran (photo_mode_hook.cpp has the hook), so a wider window's FOV is in it. Reads only, and only while the wheel
// or the small preview is on.

#include <cstdint>

#include <rex/memory/utils.h>

#include "portal_rex/player_places.h"

namespace {
constexpr uint32_t kView = 0x70, kProjection = 0xB0;
}  // namespace

void NoteSceneCamera(uint8_t* base, uint32_t camera) {
  if (camera < 0x40000000 || camera >= 0xC0000000 || !skylanders::PlayerPlacesWanted()) return;
  float view[16], projection[16];
  for (uint32_t i = 0; i < 16; ++i) {
    view[i] = rex::memory::load_and_swap<float>(base + camera + kView + 4 * i);
    projection[i] = rex::memory::load_and_swap<float>(base + camera + kProjection + 4 * i);
  }
  skylanders::NoteGameCamera(view, projection);
}
