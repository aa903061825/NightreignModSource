#include "EmoteApi.h"
#include "EmoteProjection.h"
#include "NativeContract.generated.h"
#include <cmath>
#include <cstring>
namespace ew::projection {
namespace {
using U64 = std::uint64_t;
constexpr U64 CameraGlobal = 0x3C0B0E8, PersCamVtable = 0x2C3B3F8, TagManager = 0x3C14A70;
template<class T> bool Read(U64 at, T& out) noexcept {
    __try { if (!at) return false; std::memcpy(&out, reinterpret_cast<void*>(at), sizeof(out)); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool Pointer(U64 p) noexcept { return p >= 0x10000 && p < 0x0000800000000000ULL && (p & 7) == 0; }
U64 Base() noexcept {
    static U64 base = 0; static bool checked = false, ok = false;
    if (!checked) {
        checked = true; base = reinterpret_cast<U64>(GetModuleHandleW(nullptr));
        IMAGE_DOS_HEADER dos{}; IMAGE_NT_HEADERS64 nt{};
        ok = Read(base, dos) && dos.e_magic == IMAGE_DOS_SIGNATURE && dos.e_lfanew > 0 && dos.e_lfanew < 0x100000 &&
            Read(base + dos.e_lfanew, nt) && nt.FileHeader.TimeDateStamp == ew_abi::Timestamp && nt.OptionalHeader.SizeOfImage == ew_abi::ImageSize;
    }
    return ok ? base : 0;
}
bool Finite(const float* v, int n) noexcept { for (int i = 0; i < n; ++i) if (!std::isfinite(v[i])) return false; return true; }
float Dot(const float* a, const float* b) noexcept { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
}
bool ReadCamera(Camera& out) noexcept {
    out = {};
    const U64 base = Base(); if (!base) return false;
    U64 camera = 0, first = 0, vtable = 0;
    if (!Read(base + CameraGlobal, camera) || !Pointer(camera) || !Read(camera, first) || !Pointer(first) ||
        !Read(first, vtable) || vtable != base + PersCamVtable) return false;
    float m[20]{};
    if (!Read(first + 0x10, m)) return false;
    if (!Finite(m, 18)) return false;
    std::memcpy(out.right, m + 0, 12); std::memcpy(out.up, m + 4, 12); std::memcpy(out.forward, m + 8, 12); std::memcpy(out.position, m + 12, 12);
    out.fovY = m[16]; out.aspect = m[17];
    if (!(out.fovY > 0.1f && out.fovY < 3.0f)) out.fovY = 0.75f;
    if (!(out.aspect > 0.3f && out.aspect < 6.0f)) out.aspect = 16.0f / 9.0f;
    const float lr = Dot(out.right, out.right), lu = Dot(out.up, out.up), lf = Dot(out.forward, out.forward);
    out.valid = lr > 0.8f && lr < 1.2f && lu > 0.8f && lu < 1.2f && lf > 0.8f && lf < 1.2f && std::fabs(out.position[0]) < 1e5f;
    return out.valid;
}
bool ReadActorPosition(std::uint64_t actor, std::uint64_t handle, float out[3]) noexcept {
    U64 actual = 0, modules = 0, physics = 0; float p[3]{};
    if (!Pointer(actor) || !Read(actor + 8, actual) || actual != handle || !Read(actor + 0x1B8, modules) || !Pointer(modules) ||
        !Read(modules + 0x68, physics) || !Pointer(physics) || !Read(physics + 0x70, p) || !Finite(p, 3) ||
        std::fabs(p[0]) > 1e5f || std::fabs(p[1]) > 1e5f || std::fabs(p[2]) > 1e5f) return false;
    if (!Read(actor + 8, actual) || actual != handle) return false;
    std::memcpy(out, p, sizeof(p)); return true;
}
bool ReadTag(std::uint64_t handle, float& x, float& y) noexcept {
    const U64 base = Base(); U64 manager = 0;
    if (!base || !handle || !Read(base + TagManager, manager) || !Pointer(manager)) return false;
    for (unsigned i = 0; i < 8; ++i) {
        const U64 slot = manager + 0x1468 + i * 0xA8; unsigned char active = 0, initialized = 0; U64 tagHandle = 0; int sx = 0, sy = 0;
        if (!Read(slot + 0x80, active) || !active || !Read(slot + 0x81, initialized) || !initialized || !Read(slot + 0x88, tagHandle) || tagHandle != handle ||
            !Read(slot + 0x90, sx) || !Read(slot + 0x94, sy)) continue;
        if (sx < 0 || sx > 1920 || sy < 0 || sy > 1080) return false;
        x = static_cast<float>(sx) / 1920.0f; y = static_cast<float>(sy) / 1080.0f; return true;
    }
    return false;
}
void Orient(Camera& c, const float anchor[3]) noexcept {
    if (!c.valid) return;
    const float to[3] = {anchor[0] - c.position[0], anchor[1] - c.position[1], anchor[2] - c.position[2]};
    if (Dot(c.forward, to) < 0) for (float& v : c.forward) v = -v;
    if (c.up[1] < 0) for (float& v : c.up) v = -v;
}
Screen Project(const Camera& c, const float world[3], float width, float height, bool mirror) noexcept {
    Screen s;
    if (!c.valid || width <= 0 || height <= 0) return s;
    const float v[3] = {world[0] - c.position[0], world[1] - c.position[1], world[2] - c.position[2]};
    const float x = Dot(v, c.right) * (mirror ? -1.0f : 1.0f), y = Dot(v, c.up), z = Dot(v, c.forward);
    s.depth = z;
    if (z < 0.2f) return s;
    const float t = std::tan(c.fovY * 0.5f);
    const float aspect = width / height;
    const float nx = x / (z * t * aspect), ny = y / (z * t);
    s.x = (nx * 0.5f + 0.5f) * width; s.y = (0.5f - ny * 0.5f) * height;
    s.inFront = std::isfinite(s.x) && std::isfinite(s.y);
    return s;
}
}
