#pragma once
#include <cstdint>

// World -> screen for head-anchored bubbles. Reads only (guarded copies):
//   CSCamera  *(base+0x3C0B0E8) -> +0 first (presented) CSPersCam:
//             +0x10 4x4 pose rows R/U/F/P, +0x50 fovY, +0x54 aspect
//   ChrIns    +0x1B8 module table -> +0x68 physics -> +0x70 position
//   Tag list  *(base+0x3C14A70)+0x1468, 8 x 0xA8 native name tags (1920x1080)
namespace ew::projection {
struct Camera {
    bool valid = false;
    float right[3]{}, up[3]{}, forward[3]{}, position[3]{};
    float fovY = 0.75f, aspect = 16.0f / 9.0f;
};
struct Screen { bool inFront = false; float x = 0, y = 0, depth = 0; };
bool ReadCamera(Camera& out) noexcept;
bool ReadActorPosition(std::uint64_t actor, std::uint64_t handle, float out[3]) noexcept;
// Native tag position for an exact actor handle, normalized 0..1.
bool ReadTag(std::uint64_t handle, float& x, float& y) noexcept;
// mirror flips the camera's stored right axis (decided by tag calibration).
Screen Project(const Camera& camera, const float world[3], float width, float height, bool mirror) noexcept;
// Fixes the forward/up sign using a point known to be in front (local player).
void Orient(Camera& camera, const float anchor[3]) noexcept;
}
