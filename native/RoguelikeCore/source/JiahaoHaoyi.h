#pragma once
// 嘉豪之路 豪意值: how many teammates the local player can see when a parry counts (QuestSystem.h jiahao::Tick). Included after
// RelicSystem.h because the teammate list is relic_sys::ab10's (refreshed every 0.5 s, the same roster 指巫女 / 协力 use).
// A teammate is seen when it is alive, within ViewRange m of the local player, and its direction from the camera lies within
// ViewCos of the camera's view direction on the ground plane (no occlusion test).
// Camera: [[exe+0x3C0B0E8]] +0x10 = 4x4 world matrix, row 3 = position (Abyss abyss_belurat_cull.h, Pose physics LOD), row 2 = the view
// axis. The axis sign is taken so it points from the camera toward the player (a follow camera looks at its character); when the axis
// disagrees with that direction by more than AxisCos, or the camera sits farther than CamNear m from the player (not in this frame),
// the camera-to-player direction is used, and without any camera the distance alone decides.
namespace quest {
namespace jiahao {
inline constexpr UP kCameraRva = 0x3C0B0E8;
inline constexpr float CamNear = 30.f, AxisCos = 0.7071f;   // 45°
inline unsigned viewLogs{};
inline bool CameraBasis(float pos[3], float axis[3]) noexcept {
    float m[16]{};
    __try {
        const UP a = Read<UP>(imageBase + kCameraRva); if (!a) return false;
        const UP c = Read<UP>(a); if (!c) return false;
        memcpy(m, reinterpret_cast<const void*>(c + 0x10), sizeof m);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    for (int i = 0; i < 16; ++i) if (!std::isfinite(m[i])) return false;
    for (int i = 12; i < 15; ++i) if (std::fabs(m[i]) > 1e5f) return false;
    const float len = std::sqrt(m[8] * m[8] + m[9] * m[9] + m[10] * m[10]);
    if (!(len > .5f && len < 2.f)) return false;
    pos[0] = m[12]; pos[1] = m[13]; pos[2] = m[14];
    axis[0] = m[8] / len; axis[1] = m[9] / len; axis[2] = m[10] / len;
    return true;
}
inline U32 MatesInView(UP player) noexcept {
    UP mates[6]{}; U32 n = 0;
    AcquireSRWLockShared(&relic_sys::ab10::mateLock);
    n = std::min<U32>(relic_sys::ab10::mateN, 6);
    for (U32 i = 0; i < n; ++i) mates[i] = relic_sys::ab10::mateActor[i];
    ReleaseSRWLockShared(&relic_sys::ab10::mateLock);
    if (!n || !player) return 0;
    fate_signals::Position me{};
    if (!fate_signals::GetPosition(player, me)) return 0;
    float cam[3]{}, axis[3]{};
    int mode = 0;   // 0 distance only, 1 camera axis, 2 camera-to-player
    float fx = 0.f, fz = 0.f, camDist = -1.f, agree = 0.f;
    if (CameraBasis(cam, axis)) {
        const float px = me.x - cam[0], pz = me.z - cam[2], pl = std::sqrt(px * px + pz * pz);
        camDist = pl;
        if (pl <= CamNear) {
            const float al = std::sqrt(axis[0] * axis[0] + axis[2] * axis[2]);
            if (pl > .3f) {fx = px / pl; fz = pz / pl; mode = 2;}
            if (al > .2f) {
                float ax = axis[0] / al, az = axis[2] / al;
                if (pl > .3f && ax * fx + az * fz < 0.f) {ax = -ax; az = -az;}
                agree = pl > .3f ? ax * fx + az * fz : 1.f;
                if (agree >= AxisCos) {fx = ax; fz = az; mode = 1;}
            }
        }
    }
    U32 seen = 0;
    for (U32 i = 0; i < n; ++i) {
        const UP m = mates[i];
        fate_signals::Position p{};
        if (!m || !fate_signals::Alive(m) || !fate_signals::GetPosition(m, p)) continue;
        if (fate_signals::Distance2(p, me) > quest_jiahao::ViewRange * quest_jiahao::ViewRange) continue;
        if (mode) {
            const float vx = p.x - cam[0], vz = p.z - cam[2], vl = std::sqrt(vx * vx + vz * vz);
            if (vl > 1.f && (fx * vx + fz * vz) / vl < quest_jiahao::ViewCos) continue;
        }
        ++seen;
    }
    if (viewLogs++ < 60)
        Log("QUEST_JIAHAO_VIEW|mates=%u|seen=%u|mode=%d|cam_dist=%.1f|axis_agree=%.2f", n, seen, mode, static_cast<double>(camDist), static_cast<double>(agree));
    return seen;
}
} // namespace jiahao
} // namespace quest
