#pragma once
#include <cmath>
#include <cstdarg>
// Per-bullet spawn hook for two 嘉豪之路 rewards:
// - 黑月大剑: the swing's TAE fires two blade-tip probes
//   (BlackMoonProbeBullet, right weapon dummy 120, 1 and 3 frames into the hit window) and then the wave (BlackMoonWaveBullet,
//   dummy 220). The wave is turned about its flight axis so its width follows the tip's path between the two probes. The wave
//   bullet shows FXR 675855, the crescent inside the native R2 wave 675856 without that wrapper's 65 deg roll: a flat model whose
//   width is its X (sizeX/Z 3 -> 6 m, Y thin), i.e. the bullet's side axis, so the swing direction becomes the side axis
//   (WaveAlongUp false). Unturned (no probes) = a level wave. A wave whose width leans up is raised by up to RaiseMax so the
//   lower end of a vertical one starts above the floor.
// -: turned only the spawn matrix, and a flying bullet loses that roll on its first
//   update. Static RE (nightreign.exe): the bullet keeps position at +0x10 and a quaternion at +0x20 (spawn 0x140354AF0 builds
//   it from the matrix); every frame the update 0x14034F114 calls its FollowType's mover through a table at 0x14034F530
//   (FollowType 0/1/3/4/5 -> 0x1403559C0, 2 -> 0x140355960). 0x1403559C0 moves the bullet and, while it was moving, rebuilds
//   the quaternion from the velocity with world up: 0x14052C150(out m[12], (0,0,0,1), -velocity) at 0x140355B27, then the
//   same matrix -> quaternion code as the spawn, then 0x140355D20 / 0x140355FE0 / 0x140350410 read +0x10/+0x20 (hit, sfx and
//   model transforms). So the roll is put back into that matrix: the call is sent to LookBuild with the bullet (rbx) as a
//   4th argument, which makes the matrix and turns it like the spawn for a wave this hook turned (held by handle =
//   BulletIns+0x08; the bullet's param id is BulletIns+0xA4, copied from emitter+0x334 by 0x14033E770).
// - 嘉豪的小圆盾: each local 想象中的敌人 orb's birth point goes to jiahao::cam (QuestSystem.h).
//   with its bullet handle (read after the spawn), and LookBuild
//   reports the orb's position every frame it moves (76140048 is FollowType 5 = the 0x3559C0 mover), so the camera follows the
//   real orbs instead of a simulation.
// Site: the only call of the per-bullet spawn 0x140343CB0, at 0x1403476C1 in the emitter volley 0x1403473D0 (once per bullet
// of a volley): (emitter, out handle, float m[12], index, p5 = [rsp+0x28]). m = 3 rows (X, Y, Z) of side | up | forward |
// position; emitter +0x334 bullet id, +0x340 owner handle (GF homing MultiShot.h / WeaponMaster.h, memory
// bullet-hit-speffect-source). GF hooks the function's entry with MinHook; this patches the call site and calls the entry,
// so both run (this first). Probes are kept per owner, as replicas of a teammate's shots spawn here too.
// Diagnostics also go to EldenNR-JiahaoWave.log beside Core (appended; only written when these bullets appear), because the
// shared test Core's own log is replaced by the next package that starts.
namespace jiahao_spawn {
inline constexpr UP CallRva = 0x3476C1, SpawnRva = 0x343CB0;
inline constexpr std::array<U8, 5> CallBytes{0xE8, 0xEA, 0xC5, 0xFF, 0xFF};   // call 0x343CB0
inline constexpr UP RelayOffset = 0xE600, RelayLimit = 0x20;   // near page: 0xE6xx..0xE7xx unused (audit: 0xDC00..0xDE00 Ironeye, 0xE300/0xE500 Scholar, 0xE800 UT quake, 0xEA00/0xEC00 sinner)
inline constexpr UP LookCallRva = 0x355B27, LookRva = 0x52C150;
inline constexpr std::array<U8, 11> LookCallBytes{0xE8, 0x24, 0x66, 0x1D, 0x00, 0x44, 0x0F, 0x28, 0x54, 0x24, 0x20};   // call 0x52C150; movaps xmm10,[rsp+0x20]
inline constexpr UP LookRelayOffset = 0xE620;   // 17 bytes: mov r9,rbx; jmp [LookBuild]
inline constexpr UP EmitterBullet = 0x334, EmitterOwner = 0x340, BulletHandle = 0x08, BulletPosition = 0x10, BulletParamId = 0xA4;
inline constexpr bool WaveAlongUp = false;
inline constexpr std::uint64_t ProbeGapMs = 500, ProbeAgeMs = 1500, HoldMs = 1500;
inline constexpr float MinSwing = 0.03f;   // m across the flight direction between the probes; less = left as spawned
inline constexpr float RaiseMax = 0.7f;    // m up for a vertical wave (x |width.y|)
inline constexpr float DualSpreadM = 0.40f;   // lateral separation per hand when both hands probe within DualActiveMs
inline constexpr std::uint64_t DualActiveMs = 600;
using SpawnFn = void(__fastcall*)(UP emitter, UP out, float* m, int index, int p5);
using LookFn = float*(__fastcall*)(float* out, const float* pos, const float* dir);
inline SpawnFn original{};
inline LookFn lookOriginal{};
struct Probes {UP owner{}; float p[2][3]{}; std::uint64_t t[2]{}; unsigned n{};};
inline std::array<std::array<Probes, 8>, 2> probes{};   // [0] right hand (10120 -> 89762424/20), [1] left hand (20120 -> 89762425/26)
inline SRWLOCK lock = SRWLOCK_INIT;
struct Hold {UP handle{}; float d[3]{}; std::uint64_t t{};};
inline std::array<Hold, 16> holds{};
inline SRWLOCK holdLock = SRWLOCK_INIT;
inline std::atomic<std::uint64_t> holdLast{};
inline std::atomic<unsigned> rollLogs{}, orbLogs{}, probeLogs{}, frameLogs{}, rolled{}, kept{}, frames{}, fileLines{};
inline std::atomic<bool> lookHooked{}, fileHeaded{};

// One line to Core's log and (capped) to EldenNR-JiahaoWave.log beside Core.
inline void WaveLog(const char* format, ...) noexcept {
    char line[360]{};
    va_list args; va_start(args, format); vsnprintf(line, sizeof line - 2, format, args); va_end(args);
    Log("%s", line);
    if (fileLines.fetch_add(1, std::memory_order_relaxed) >= 400) return;
    wchar_t path[1100]{};
    if (!GetModuleFileNameW(moduleHandle, path, 1000)) return;
    wchar_t* slash = wcsrchr(path, L'\\'); if (!slash) return;
    if (wcscpy_s(slash + 1, std::size(path) - static_cast<size_t>(slash + 1 - path), L"EldenNR-JiahaoWave.log")) return;
    const bool first = !fileHeaded.exchange(true);
    DWORD disposition = OPEN_ALWAYS;
    if (first) {WIN32_FILE_ATTRIBUTE_DATA a{}; if (GetFileAttributesExW(path, GetFileExInfoStandard, &a) && (a.nFileSizeHigh || a.nFileSizeLow > 512u * 1024u)) disposition = CREATE_ALWAYS;}
    HANDLE h = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    char text[520]{}; int n = 0;
    if (first) {
        SYSTEMTIME t{}; GetLocalTime(&t);
        n = sprintf_s(text, "== session %04u-%02u-%02u %02u:%02u:%02u pid=%lu spawn_hook=1 look_hook=%u\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
                      GetCurrentProcessId(), lookHooked.load() ? 1u : 0u);
        if (n < 0) n = 0;
    }
    const int m = sprintf_s(text + n, sizeof text - static_cast<size_t>(n), "%llu|%s\n", static_cast<unsigned long long>(GetTickCount64()), line);
    DWORD written = 0;
    if (m > 0) WriteFile(h, text, static_cast<DWORD>(n + m), &written, nullptr);
    CloseHandle(h);
}

inline void Record(int hand, UP owner, const float* m, std::uint64_t now) noexcept {
    AcquireSRWLockExclusive(&lock);
    auto& table = probes[hand ? 1 : 0];
    Probes* slot = nullptr; Probes* oldest = &table[0];
    for (auto& s : table) {if (s.owner == owner) {slot = &s; break;} if (s.t[1] < oldest->t[1]) oldest = &s;}
    if (!slot) {slot = oldest; *slot = Probes{}; slot->owner = owner;}
    for (int i = 0; i < 3; ++i) slot->p[0][i] = slot->p[1][i];
    slot->t[0] = slot->t[1];
    slot->p[1][0] = m[3]; slot->p[1][1] = m[7]; slot->p[1][2] = m[11]; slot->t[1] = now;
    if (slot->n < 2) ++slot->n;
    ReleaseSRWLockExclusive(&lock);
}
// 0 = got the swing; else why not: 1 no probes for this owner, 2 only one probe, 3 probes too far apart, 4 probes too old.
// When dual != nullptr, reports whether the other hand also recorded a probe for this owner within DualActiveMs.
inline int Swing(int hand, UP owner, float* d, std::uint64_t now, float* mid = nullptr, bool* dual = nullptr) noexcept {
    int why = 1;
    bool other = false;
    AcquireSRWLockShared(&lock);
    const auto& table = probes[hand ? 1 : 0];
    for (const auto& s : table) {
        if (s.owner != owner) continue;
        if (s.n < 2) why = 2;
        else if (s.t[1] - s.t[0] > ProbeGapMs) why = 3;
        else if (now - s.t[1] > ProbeAgeMs) why = 4;
        else {
            for (int i = 0; i < 3; ++i) {
                d[i] = s.p[1][i] - s.p[0][i];
                if (mid) mid[i] = 0.5f * (s.p[0][i] + s.p[1][i]);
            }
            why = 0;
        }
        break;
    }
    if (dual) {
        const auto& otable = probes[hand ? 0 : 1];
        for (const auto& s : otable) {
            if (s.owner == owner && s.n >= 1 && now >= s.t[1] && now - s.t[1] <= DualActiveMs) {other = true; break;}
        }
        *dual = other;
    }
    ReleaseSRWLockShared(&lock);
    return why;
}
// Dual-wield lateral separation: shift wave spawn horizontally toward this hand's blade-tip midpoint (perpendicular to forward).
inline float DualShift(float* m, const float* mid) noexcept {
    const float fx = m[2], fz = m[10];
    const float lf = std::sqrt(fx * fx + fz * fz);
    if (!(lf > 1e-4f)) return 0.f;
    const float fhx = fx / lf, fhz = fz / lf;
    const float rx = mid[0] - m[3], rz = mid[2] - m[11];
    const float along = rx * fhx + rz * fhz;
    const float lx = rx - along * fhx, lz = rz - along * fhz;
    const float ll = std::sqrt(lx * lx + lz * lz);
    if (!(ll >= 0.05f)) return 0.f;
    m[3] += (lx / ll) * DualSpreadM;
    m[11] += (lz / ll) * DualSpreadM;
    return DualSpreadM;
}
// Turns m about its forward axis so the chosen axis (up when WaveAlongUp, else side) follows d taken across the flight
// direction (the sign closest to the old axis; handedness and axis lengths kept). Absolute: a second pass changes nothing.
// False = left as it was; deg = the turn made.
inline bool Turn(float* m, const float* d, float* deg) noexcept {
    float f[3] = {m[2], m[6], m[10]}, s[3] = {m[0], m[4], m[8]}, u[3] = {m[1], m[5], m[9]};
    const float lf = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]), ls = std::sqrt(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]),
                lu = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    if (!(lf > 1e-4f) || !(ls > 1e-4f) || !(lu > 1e-4f)) return false;
    for (auto& x : f) x /= lf;
    const float along = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
    float n[3] = {d[0] - along * f[0], d[1] - along * f[1], d[2] - along * f[2]};
    const float ln = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (!(ln >= MinSwing)) return false;
    for (auto& x : n) x /= ln;
    const float* old = WaveAlongUp ? u : s;
    const float lold = WaveAlongUp ? lu : ls;
    if (n[0] * old[0] + n[1] * old[1] + n[2] * old[2] < 0) for (auto& x : n) x = -x;
    const float c[3] = {f[1] * s[2] - f[2] * s[1], f[2] * s[0] - f[0] * s[2], f[0] * s[1] - f[1] * s[0]};   // f x s (= u when right-handed)
    const float hand = (c[0] * u[0] + c[1] * u[1] + c[2] * u[2]) < 0 ? -1.f : 1.f;
    const float cosr = (n[0] * old[0] + n[1] * old[1] + n[2] * old[2]) / lold;
    if (WaveAlongUp) {
        const float side[3] = {hand * (n[1] * f[2] - n[2] * f[1]), hand * (n[2] * f[0] - n[0] * f[2]), hand * (n[0] * f[1] - n[1] * f[0])};   // n x f
        m[1] = n[0] * lu; m[5] = n[1] * lu; m[9] = n[2] * lu;
        m[0] = side[0] * ls; m[4] = side[1] * ls; m[8] = side[2] * ls;
    } else {
        const float up[3] = {hand * (f[1] * n[2] - f[2] * n[1]), hand * (f[2] * n[0] - f[0] * n[2]), hand * (f[0] * n[1] - f[1] * n[0])};   // f x n
        m[0] = n[0] * ls; m[4] = n[1] * ls; m[8] = n[2] * ls;
        m[1] = up[0] * lu; m[5] = up[1] * lu; m[9] = up[2] * lu;
    }
    *deg = std::acos(cosr > 1.f ? 1.f : cosr < -1.f ? -1.f : cosr) * 57.29578f;
    return true;
}
// Metres to lift a turned wave: RaiseMax x how much its width axis points up (world Y), so a vertical crescent centred at the
// chest does not start half in the floor.
inline float Raise(const float* m) noexcept {
    const int c = WaveAlongUp ? 1 : 0;
    const float a[3] = {m[c], m[4 + c], m[8 + c]};
    const float l = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    return l > 1e-4f ? RaiseMax * std::fabs(a[1]) / l : 0.f;
}
inline void Keep(UP handle, const float* d, std::uint64_t now) noexcept {
    AcquireSRWLockExclusive(&holdLock);
    Hold* slot = &holds[0];
    for (auto& h : holds) {if (h.handle == handle) {slot = &h; break;} if (h.t < slot->t) slot = &h;}
    slot->handle = handle; for (int i = 0; i < 3; ++i) slot->d[i] = d[i]; slot->t = now;
    ReleaseSRWLockExclusive(&holdLock);
    holdLast.store(now, std::memory_order_relaxed);
}
inline bool Held(UP handle, float* d, std::uint64_t now) noexcept {
    bool ok = false;
    AcquireSRWLockShared(&holdLock);
    for (const auto& h : holds) if (h.handle == handle && h.handle && now - h.t <= HoldMs) {for (int i = 0; i < 3; ++i) d[i] = h.d[i]; ok = true; break;}
    ReleaseSRWLockShared(&holdLock);
    return ok;
}
// The per-frame matrix of a moving bullet (world-up look along its velocity): a wave this hook turned gets the same turn again.
inline void Reroll(float* out, UP bullet, std::uint64_t now) noexcept {
    const auto last = holdLast.load(std::memory_order_relaxed);
    if (!last || now - last > HoldMs) return;
    const int bid = *reinterpret_cast<const int*>(bullet + BulletParamId);
    if (bid != quest_jiahao::BlackMoonWaveBullet && bid != quest_jiahao::BlackMoonWaveBulletL) return;
    const UP handle = *reinterpret_cast<const UP*>(bullet + BulletHandle);
    float d[3]{}, deg = -1.f;
    if (!Held(handle, d, now) || !Turn(out, d, &deg)) return;
    const unsigned n = frames.fetch_add(1, std::memory_order_relaxed) + 1;
    if (frameLogs.fetch_add(1, std::memory_order_relaxed) < 16)
        WaveLog("BLACK_MOON_WAVE_FRAME|handle=%llx|deg=%.1f|side=%.2f,%.2f,%.2f|fwd=%.2f,%.2f,%.2f|frames=%u", static_cast<unsigned long long>(handle), double(deg),
                double(out[0]), double(out[4]), double(out[8]), double(out[2]), double(out[6]), double(out[10]), n);
}
// a followed 想象中的敌人 orb moved this frame (position BulletIns +0x10, already advanced by the mover before this call).
inline void Track(UP bullet, std::uint64_t now) noexcept {
    const auto last = quest::jiahao::cam::orbLast.load(std::memory_order_relaxed);
    if (!last || now < last || now - last > quest_jiahao::OrbLifeMs) return;
    if (*reinterpret_cast<const int*>(bullet + BulletParamId) != quest_jiahao::PhantomOrbBullet) return;
    quest::jiahao::cam::SeeOrb(*reinterpret_cast<const UP*>(bullet + BulletHandle), reinterpret_cast<const float*>(bullet + BulletPosition), now);
}
inline float* __fastcall LookBuild(float* out, const float* pos, const float* dir, UP bullet) {
    float* result = lookOriginal(out, pos, dir);
    if (out && bullet) {__try {const auto now = GetTickCount64(); Reroll(out, bullet, now); Track(bullet, now);} __except (EXCEPTION_EXECUTE_HANDLER) {}}
    return result;
}
inline UP LocalHandle() noexcept {const UP p = LocalPlayer(); return p ? Read<UP>(p + 8) : 0;}
// True = a wave was turned (d = the swing to keep for it). orb = a local 想象中的敌人 orb (followed once its handle exists).
inline SRWLOCK hawkLock=SRWLOCK_INIT;
inline UP hawkOwner{};
inline std::uint64_t hawkUntil{};
inline fate_signals::Position hawkPoint{};
inline void HawkArm(UP owner,fate_signals::Position at,std::uint64_t now) noexcept {
    AcquireSRWLockExclusive(&hawkLock);
    hawkPoint=at; hawkOwner=owner; hawkUntil=now+750;
    ReleaseSRWLockExclusive(&hawkLock);
}
inline bool HawkPlace(UP owner,float* m,std::uint64_t now) noexcept {
    AcquireSRWLockExclusive(&hawkLock);
    const bool ok=owner&&owner==hawkOwner&&now<=hawkUntil;
    const auto p=hawkPoint;
    if(ok)hawkOwner=0;
    ReleaseSRWLockExclusive(&hawkLock);
    if(ok){m[3]=p.x;m[7]=p.y;m[11]=p.z;}
    return ok;
}
// 大狗嚼嚼嚼 蓄力发射 (BeastLaunch.inc): the one blow of this machine's beast that is waiting for its place.
inline SRWLOCK blastLock=SRWLOCK_INIT;
inline UP blastOwner{};
inline std::uint64_t blastUntil{};
inline fate_signals::Position blastPoint{};
inline void BlastArm(UP owner,fate_signals::Position at,std::uint64_t now) noexcept {
    AcquireSRWLockExclusive(&blastLock);
    blastPoint=at; blastOwner=owner; blastUntil=now+750;
    ReleaseSRWLockExclusive(&blastLock);
}
inline bool BlastPlace(UP owner,float* m,std::uint64_t now) noexcept {
    AcquireSRWLockExclusive(&blastLock);
    const bool ok=owner&&owner==blastOwner&&now<=blastUntil;
    const auto p=blastPoint;
    if(ok)blastOwner=0;
    ReleaseSRWLockExclusive(&blastLock);
    if(ok){m[3]=p.x;m[7]=p.y;m[11]=p.z;}
    return ok;
}
// The three weapons can each fire twice per six-action cycle. Each sword also has its own emitter.
struct OmenOrigin {UP owner{}; std::uint64_t expire{}; fate_signals::Position at{};};
inline SRWLOCK omenLock=SRWLOCK_INIT;
inline OmenOrigin omen[14]{};
inline void OmenArm(UP owner,U32 slot,fate_signals::Position at,std::uint64_t now) noexcept {
    if(slot>=14)return;
    AcquireSRWLockExclusive(&omenLock);
    omen[slot]={owner,now+750,at};
    ReleaseSRWLockExclusive(&omenLock);
}
inline bool OmenPlace(UP owner,U32 slot,float* m,std::uint64_t now) noexcept {
    if(!owner||slot>=14||!m)return false;
    AcquireSRWLockExclusive(&omenLock);
    auto& p=omen[slot];
    const bool ok=p.owner==owner&&now<=p.expire;
    if(ok){m[3]=p.at.x;m[7]=p.at.y;m[11]=p.at.z;p={};}
    ReleaseSRWLockExclusive(&omenLock);
    return ok;
}
// Local c2130 scenery shots. Their seven pools never share an origin with
// the fourteen damaging emitters above, even with six simultaneous owners.
constexpr U32 OmenFirst=8975400, OmenPool=12, OmenKinds=7;
struct OmenShot {UP actor{};std::uint64_t until{};float basis[12]{};};
inline OmenShot omenShot[OmenKinds*OmenPool]{};
inline U32 omenNext[OmenKinds]{};
inline U32 ArmLight(UP actor,U32 kind,fate_signals::Position pos,float dx,float dz,float pitch,std::uint64_t now) noexcept {
 if(!actor||kind>=OmenKinds||!fate_signals::Valid(pos))return 0;
 const float sn=std::sin(pitch),cs=std::cos(pitch);
 OmenShot shot{actor,now+600,{
    dz, -sn*dx, cs*dx, pos.x,
    0.f, cs, sn, pos.y,
    -dx, -sn*dz, cs*dz, pos.z}};
 U32 id=0;
 AcquireSRWLockExclusive(&omenLock);
 for(U32 i=0;i<OmenPool;++i){
    const auto index=kind*OmenPool+(omenNext[kind]++%OmenPool);
    auto& slot=omenShot[index];
    if(!slot.actor||now>slot.until){slot=shot;id=OmenFirst+index;break;}
 }
 ReleaseSRWLockExclusive(&omenLock);
 return id;
}
inline bool PlaceLight(UP actor,U32 id,float* m,std::uint64_t now) noexcept {
 if(!actor||!m||id-OmenFirst>=OmenKinds*OmenPool)return false;
 AcquireSRWLockExclusive(&omenLock);
 auto& slot=omenShot[id-OmenFirst];
 const bool ok=slot.actor==actor&&now<=slot.until;
 const auto copy=slot;
 if(ok)slot={};
 ReleaseSRWLockExclusive(&omenLock);
 if(ok)memcpy(m,copy.basis,sizeof copy.basis);
 return ok;
}

inline bool OnSpawn(UP emitter, float* m, float* d, bool* orb) noexcept {
    const int id = Read<int>(emitter + EmitterBullet, -1);
    if(U32(id)-OmenFirst<OmenPool*OmenKinds){
        const bool placed=PlaceLight(Read<UP>(emitter+EmitterOwner),U32(id),m,GetTickCount64());
        if(!placed)m[7]=-9999.f;
        
        return false;
    }
    if(U32(id)-8975301u<14u){
        if(!OmenPlace(Read<UP>(emitter+EmitterOwner),U32(id)-8975301u,m,GetTickCount64()))
            m[7]=-9999.f; // Unmatched emitter: never strike at the holder's feet.
        return false;
    }
    if(id==8975108){if(!BlastPlace(Read<UP>(emitter+EmitterOwner),m,GetTickCount64()))m[7]=-9999.f;return false;}   // 大狗嚼嚼嚼 蓄力发射: another machine's copy of the blow strikes nothing
    if(id==8972270){HawkPlace(Read<UP>(emitter+EmitterOwner),m,GetTickCount64());return false;}
    const bool isProbeR = id == quest_jiahao::BlackMoonProbeBullet;
    const bool isProbeL = id == quest_jiahao::BlackMoonProbeBulletL;
    const bool isWaveR = id == quest_jiahao::BlackMoonWaveBullet;
    const bool isWaveL = id == quest_jiahao::BlackMoonWaveBulletL;
    if (!isProbeR && !isProbeL && !isWaveR && !isWaveL && id != quest_jiahao::PhantomOrbBullet) return false;
    const UP owner = Read<UP>(emitter + EmitterOwner);
    const auto now = GetTickCount64();
    if (isProbeR || isProbeL) {
        const int hand = isProbeL ? 1 : 0;
        Record(hand, owner, m, now);
        if (probeLogs.fetch_add(1, std::memory_order_relaxed) < 40) WaveLog("BLACK_MOON_PROBE|hand=%c|owner=%llx|at=%.2f,%.2f,%.2f", hand ? 'L' : 'R', static_cast<unsigned long long>(owner), double(m[3]), double(m[7]), double(m[11]));
        return false;
    }
    if (id == quest_jiahao::PhantomOrbBullet) {
        const bool local = owner && owner == LocalHandle();
        *orb = local;
        if (orbLogs.fetch_add(1, std::memory_order_relaxed) < 24) WaveLog("JIAHAO_ORB_BIRTH|local=%u|at=%.1f,%.1f,%.1f", local ? 1u : 0u, double(m[3]), double(m[7]), double(m[11]));
        return false;
    }
    const int hand = isWaveL ? 1 : 0;
    float deg = -1.f, raise = 0.f, sideOff = 0.f, mid[3]{};
    bool dual = false;
    const float fwd[3] = {m[2], m[6], m[10]};
    const int why = Swing(hand, owner, d, now, mid, &dual);
    const bool turned = !why && Turn(m, d, &deg);
    if (turned) {raise = Raise(m); m[7] += raise;}
    if (!why && dual) sideOff = DualShift(m, mid);
    (turned ? rolled : kept).fetch_add(1, std::memory_order_relaxed);
    if (rollLogs.fetch_add(1, std::memory_order_relaxed) < 60)
        WaveLog("BLACK_MOON_WAVE_ROLL|hand=%c|turned=%u|why=%d|deg=%.1f|swing=%.2f,%.2f,%.2f|fwd=%.2f,%.2f,%.2f|raise=%.2f|dual=%u|side_off=%.2f|owner=%llx|rolled=%u|kept=%u", hand ? 'L' : 'R', turned ? 1u : 0u, why, double(deg),
                double(d[0]), double(d[1]), double(d[2]), double(fwd[0]), double(fwd[1]), double(fwd[2]), double(raise), dual ? 1u : 0u, double(sideOff), static_cast<unsigned long long>(owner), rolled.load(), kept.load());
    return turned;
}
// bullet per tagged attack (100/104) counts, never the remaining cloud or its children.
inline bool PerfumeLead(int id) noexcept {
    if(unsigned(id)-17900154u>17902768u-17900154u)return false;
    switch(id){
        case 17900154: case 17900706: case 17901258: case 17901810: case 17902362: // judge 30
        case 17900165: case 17900717: case 17901269: case 17901821: case 17902373: // judge 105
        case 17900175: case 17900727: case 17901279: case 17901831: case 17902383: // judge 115
        case 17900263: case 17900815: case 17901367: case 17901919: case 17902472: // judge 230
        case 17900369: case 17900921: case 17901473: case 17902025: case 17902578: // judge 430
        case 17900385: case 17900937: case 17901489: case 17902041: case 17902594: // judge 610
        case 17900395: case 17900947: case 17901499: case 17902051: case 17902604: // judge 635
        case 17900417: case 17900969: case 17901521: case 17902073: case 17902626: // judge 710
        case 17900427: case 17900979: case 17901531: case 17902083: case 17902636: // judge 735
        case 17900469: case 17901021: case 17901573: case 17902125: case 17902678: // judge 830
        case 17900539: case 17901091: case 17901643: case 17902195: case 17902748: // judge 920
        case 17900559: case 17901111: case 17901663: case 17902215: case 17902768: // judge 940
            return true;
        default:return false;
    }
}
struct PerfumeThrow {UP owner{}; ULONGLONG at{}; int arm{},fire{};};
inline PerfumeThrow perfumePending{};
inline SRWLOCK perfumeLock=SRWLOCK_INIT;
inline void PerfumeQueue(UP owner,UP handle) noexcept {
    if(!owner||owner==~UP{}||!handle||handle==~UP{}||!private_trance::originalHas)return;
    const UP player=LocalPlayer();
    if(!player||owner!=Read<UP>(player+8))return;
    const bool holy=private_trance::Marked(player,ut_quake::ArmHoly);
    if(!holy&&!private_trance::Marked(player,ut_quake::ArmBlood))return;
    const int fire=holy?ut_quake::FireHoly:ut_quake::FireBlood;
    if(private_trance::Marked(player,fire))return;
    // Do not generate another bullet recursively while the native emitter is active.
    AcquireSRWLockExclusive(&perfumeLock);
    perfumePending={owner,GetTickCount64(),holy?ut_quake::ArmHoly:ut_quake::ArmBlood,fire};
    ReleaseSRWLockExclusive(&perfumeLock);
}
inline void PerfumeTick(UP player) noexcept {
    AcquireSRWLockExclusive(&perfumeLock);
    const auto shot=perfumePending;perfumePending={};
    ReleaseSRWLockExclusive(&perfumeLock);
    if(!shot.owner||!player||GetTickCount64()-shot.at>250||shot.owner!=Read<UP>(player+8)||
       !private_trance::originalHas||!private_trance::originalApply)return;
    if(private_trance::Marked(player,shot.arm)&&!private_trance::Marked(player,shot.fire))
        private_trance::originalApply(reinterpret_cast<void*>(player),shot.fire,false);
}
inline void __fastcall Spawn(UP emitter, UP out, float* m, int index, int p5) {
    float d[3]{}, at[3]{}; bool keep = false, orb = false;
    if (emitter && m) {__try {keep = OnSpawn(emitter, m, d, &orb); at[0] = m[3]; at[1] = m[7]; at[2] = m[11];} __except (EXCEPTION_EXECUTE_HANDLER) {keep = orb = false;}}
    const UP perfumeOwner=emitter&&out&&PerfumeLead(Read<int>(emitter+EmitterBullet,-1))?
        Read<UP>(emitter+EmitterOwner):0;
    original(emitter, out, m, index, p5);
    if(perfumeOwner)PerfumeQueue(perfumeOwner,Read<UP>(out));
    if ((keep || orb) && out) {__try {
        const UP handle = *reinterpret_cast<const UP*>(out);
        if (handle && handle != ~UP{0}) {
            const auto now = GetTickCount64();
            if (keep) Keep(handle, d, now);
            if (orb && lookHooked.load(std::memory_order_relaxed)) quest::jiahao::cam::AddOrb(handle, at[0], at[1], at[2], now);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}}
}
// The look relay: the 4th argument = the bullet (rbx at the call), then an absolute jump to LookBuild.
inline Code LookRelay(UP target) noexcept {Code c; c.bytes({0x49, 0x89, 0xD9}); c.absolute(target); return c;}
// Optional: a guard miss leaves the waves level (as spawned) and the camera on the fixed hold (logged); the rest of Core installs.
inline bool Prepare(U8* memory, UP start, std::vector<Patch>& patches) noexcept {
    if (!ExactGuard(CallRva, CallBytes.data(), CallBytes.size())) {Log("JIAHAO_SPAWN_SKIP|native_guard");return false;}
    original = Fn<SpawnFn>(SpawnRva);
    for (UP i = 0; i < RelayLimit; ++i) if (memory[RelayOffset + i]) {Log("JIAHAO_SPAWN_SKIP|relay_busy");return false;}
    Code relay; relay.absolute(reinterpret_cast<UP>(&Spawn));
    memcpy(memory + RelayOffset, relay.b.data(), relay.b.size());
    auto patch = JumpPatch(imageBase + CallRva, CallBytes.data(), 5, start + RelayOffset);
    if (!patch.address) return false;
    patch.after[0] = 0xE8; patches.push_back(patch);
    quest::jiahao::cam::spawnHooked.store(true);
    // the per-frame roll: optional on its own (without it a wave keeps its roll for the first frame only)
    bool look = false;
    if (!ExactGuard(LookCallRva, LookCallBytes.data(), LookCallBytes.size())) Log("JIAHAO_LOOK_SKIP|native_guard");
    else {
        bool free = true; for (UP i = 0; i < RelayLimit; ++i) if (memory[LookRelayOffset + i]) free = false;
        if (!free) Log("JIAHAO_LOOK_SKIP|relay_busy");
        else {
            lookOriginal = Fn<LookFn>(LookRva);
            const Code lr = LookRelay(reinterpret_cast<UP>(&LookBuild));
            memcpy(memory + LookRelayOffset, lr.b.data(), lr.b.size());
            auto lp = JumpPatch(imageBase + LookCallRva, LookCallBytes.data(), 5, start + LookRelayOffset);
            if (lp.address) {lp.after[0] = 0xE8; patches.push_back(lp); look = true;}
        }
    }
    lookHooked.store(look);
    quest::jiahao::cam::lookHooked.store(look);
    Log("JIAHAO_SPAWN_PREPARED|call=%llx|relay=%llx|wave_along_up=%u|look=%u|look_call=%llx|look_relay=%llx|raise_max=%.2f", static_cast<unsigned long long>(CallRva),
        static_cast<unsigned long long>(RelayOffset), WaveAlongUp ? 1u : 0u, look ? 1u : 0u, static_cast<unsigned long long>(LookCallRva),
        static_cast<unsigned long long>(LookRelayOffset), double(RaiseMax));
    return true;
}
#ifdef NATIVE_SELFTEST
inline bool Near(float a, float b) noexcept {return std::fabs(a - b) < 1e-3f;}
inline void Basis(float* m) noexcept {const float b[12] = {1, 0, 0, 5, 0, 1, 0, 6, 0, 0, 1, 7}; memcpy(m, b, sizeof b);}
// Axis the wave's width runs along (WaveAlongUp ? up : side) and the other one.
inline void Axis(const float* m, bool width, float* a) noexcept {const int c = (width == WaveAlongUp) ? 1 : 0; a[0] = m[c]; a[1] = m[4 + c]; a[2] = m[8 + c];}
inline int Fixtures() {
    float m[12], deg = -1.f, a[3];
    // basis: side = X, up = Y, forward = Z. The width axis starts on X (side) or Y (up).
    const float w0[3] = {WaveAlongUp ? 0.f : 1.f, WaveAlongUp ? 1.f : 0.f, 0.f}, o0[3] = {WaveAlongUp ? 1.f : 0.f, WaveAlongUp ? 0.f : 1.f, 0.f};
    // a swing along the width axis (plus some forward travel) leaves it as it is
    Basis(m); {const float d[3] = {w0[0] * -0.5f, w0[1] * -0.5f, 0.2f};
        Axis(m, true, a); if (!Turn(m, d, &deg) || !Near(deg, 0) || (Axis(m, true, a), !Near(a[0], w0[0]) || !Near(a[1], w0[1]))) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|along\n"); return 1;}}
    // a swing across it turns the wave 90 deg (width = the swing line), still right-handed, position kept
    Basis(m); {const float d[3] = {o0[0] * -0.4f, o0[1] * -0.4f, 0.1f};
        if (!Turn(m, d, &deg) || !Near(deg, 90) || !Near(m[3], 5) || !Near(m[7], 6) || !Near(m[11], 7)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|across\n"); return 2;}
        Axis(m, true, a); if (!Near(std::fabs(a[0]), o0[0]) || !Near(std::fabs(a[1]), o0[1])) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|across_axis\n"); return 3;}
        const float s[3] = {m[0], m[4], m[8]}, u[3] = {m[1], m[5], m[9]};
        if (!Near(s[0] * u[1] - s[1] * u[0], 1)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|handedness\n"); return 4;}}   // (s x u).z stays +1 (= forward)
    // diagonal 45, and a second pass changes nothing
    Basis(m); {const float d[3] = {0.3f, 0.3f, 0.f}; if (!Turn(m, d, &deg) || !Near(deg, 45)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|diagonal\n"); return 5;}
        float again[12]; memcpy(again, m, sizeof m); if (!Turn(again, d, &deg) || !Near(deg, 0)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|idempotent\n"); return 6;}}
    // a thrust (tip moving along the flight) leaves it
    Basis(m); {const float d[3] = {0.01f, 0.f, 0.8f}; if (Turn(m, d, &deg) || !Near(m[0], 1) || !Near(m[5], 1)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|thrust\n"); return 7;}}
    // axis lengths are kept
    Basis(m); m[0] = 2; m[5] = 3; {const float d[3] = {o0[0], o0[1], 0.f}; if (!Turn(m, d, &deg) || !Near(std::sqrt(m[1] * m[1] + m[5] * m[5] + m[9] * m[9]), 3) || !Near(std::sqrt(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]), 2)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|scale\n"); return 8;}}
    // probes: two records give the tip's movement; a stale pair gives nothing, with the reason
    probes = {}; {const float pa[12] = {0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3}, pb[12] = {0, 0, 0, 1.5f, 0, 0, 0, 2, 0, 0, 0, 3}; float d[3]{};
        Record(0, 77, pa, 1000); if (Swing(0, 77, d, 1010) != 2) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|probe_one\n"); return 9;}
        Record(0, 77, pb, 1066);
        if (Swing(0, 77, d, 1100) != 0 || !Near(d[0], 0.5f) || Swing(0, 78, d, 1100) != 1 || Swing(0, 77, d, 5000) != 4) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|probes\n"); return 10;}
        Record(0, 77, pa, 3000); if (Swing(0, 77, d, 3010) != 3) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|probe_gap\n"); return 11;}}
    probes = {};
    // raise: a vertical width lifts by RaiseMax, a level one not at all, 45 deg by RaiseMax x 0.707
    Basis(m); if (!Near(Raise(m), WaveAlongUp ? RaiseMax : 0.f)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|raise_level\n"); return 12;}
    Basis(m); {const float d[3] = {o0[0], o0[1], 0.f}; Turn(m, d, &deg); if (!Near(Raise(m), WaveAlongUp ? 0.f : RaiseMax)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|raise_vertical\n"); return 13;}}
    Basis(m); {const float d[3] = {0.3f, 0.3f, 0.f}; Turn(m, d, &deg); if (!Near(Raise(m), RaiseMax * 0.70710678f)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|raise_diagonal\n"); return 14;}}
    // per frame: a held wave's look matrix gets the same turn; other bullets, unknown handles and old holds are left alone
    holds = {}; holdLast.store(0);
    {alignas(16) U8 bullet[0x100]{}; const int wave = quest_jiahao::BlackMoonWaveBullet, other = quest_jiahao::BlackMoonProbeBullet; const UP handle = 0x1234567;
        memcpy(bullet + BulletParamId, &wave, 4); memcpy(bullet + BulletHandle, &handle, 8);
        const float d[3] = {o0[0], o0[1], 0.f};
        Basis(m); Reroll(m, reinterpret_cast<UP>(bullet), 1000); if (!Near(m[0], 1) || !Near(m[5], 1)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|reroll_none\n"); return 15;}
        Keep(handle, d, 1000);
        Basis(m); Reroll(m, reinterpret_cast<UP>(bullet), 1100); Axis(m, true, a); if (!Near(std::fabs(a[0]), o0[0]) || !Near(std::fabs(a[1]), o0[1])) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|reroll_turn\n"); return 16;}
        Basis(m); Reroll(m, reinterpret_cast<UP>(bullet), 1000 + HoldMs + 1); if (!Near(m[0], 1) || !Near(m[5], 1)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|reroll_old\n"); return 17;}
        memcpy(bullet + BulletParamId, &other, 4);
        Basis(m); Reroll(m, reinterpret_cast<UP>(bullet), 1100); if (!Near(m[0], 1) || !Near(m[5], 1)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|reroll_other\n"); return 18;}
        const UP stranger = 0x99; memcpy(bullet + BulletParamId, &wave, 4); memcpy(bullet + BulletHandle, &stranger, 8);
        Basis(m); Reroll(m, reinterpret_cast<UP>(bullet), 1100); if (!Near(m[0], 1) || !Near(m[5], 1)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|reroll_stranger\n"); return 19;}}
    holds = {}; holdLast.store(0); frames.store(0); frameLogs.store(0); fileLines.store(0); fileHeaded.store(false);
    // the relays: spawn = absolute jump; look = mov r9,rbx then the absolute jump; both patches are CALLs
    Code relay; relay.absolute(0x1234);
    if (relay.b.size() != 14 || relay.b[0] != 0xFF || relay.b[1] != 0x25) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|relay\n"); return 20;}
    const Code lr = LookRelay(0x1234);
    if (lr.b.size() != 17 || lr.b[0] != 0x49 || lr.b[1] != 0x89 || lr.b[2] != 0xD9 || lr.b[3] != 0xFF || lr.b[4] != 0x25 || lr.b.size() > RelayLimit || LookRelayOffset < RelayOffset + RelayLimit) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|look_relay\n"); return 21;}
    if (LookCallBytes[0] != 0xE8 || static_cast<UP>(LookCallRva + 5 + 0x1D6624) != LookRva) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|look_call\n"); return 22;}
    // orb camera: real orbs reported per frame; gone near the chest ends the wave, gone far / unseen / passed drop one orb
    {namespace jc = quest::jiahao::cam;
        const auto reset = [] {jc::orbs = {}; jc::orbLast.store(0);};
        const jc::Pos chest{0.f, 1.f, 0.f, 0.f};
        const float far10[3] = {10.f, 1.f, 0.f}, near1[3] = {1.f, 1.f, 0.f}, d3[3] = {3.f, 1.f, 0.f}, d9[3] = {9.f, 1.f, 0.f};
        reset(); jc::AddOrb(0x11, 20.f, 1.f, 0.f, 1000); jc::AddOrb(0x22, -20.f, 1.f, 0.f, 1000);
        jc::SeeOrb(0x11, far10, 1100); jc::SeeOrb(0x22, far10, 1100); jc::SeeOrb(0x33, near1, 1100);
        auto s = jc::StepOrbs(&chest, 1200); if (s.left != 2 || s.hit || s.gone) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|orb_live\n"); return 23;}
        jc::SeeOrb(0x11, near1, 1300); jc::SeeOrb(0x22, far10, 1300); jc::SeeOrb(0x22, far10, 1550);
        s = jc::StepOrbs(&chest, 1600); if (s.hit != 1 || s.left != 0 || jc::orbs[1].born) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|orb_near_ends_wave\n"); return 24;}
        reset(); jc::AddOrb(0x11, 20.f, 1.f, 0.f, 1000); jc::SeeOrb(0x11, far10, 1100);
        s = jc::StepOrbs(&chest, 1400); if (s.gone != 1 || s.hit || s.left) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|orb_far\n"); return 25;}
        reset(); jc::AddOrb(0x11, 20.f, 1.f, 0.f, 1000);
        s = jc::StepOrbs(&chest, 1000 + quest_jiahao::OrbUnseenMs - 1); if (s.left != 1) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|orb_unseen_wait\n"); return 26;}
        s = jc::StepOrbs(&chest, 1000 + quest_jiahao::OrbUnseenMs); if (s.gone != 1 || s.left) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|orb_unseen_drop\n"); return 27;}
        reset(); jc::AddOrb(0x11, 20.f, 1.f, 0.f, 1000); jc::SeeOrb(0x11, d3, 1100); jc::StepOrbs(&chest, 1100);
        jc::SeeOrb(0x11, d9, 1200); s = jc::StepOrbs(&chest, 1200); if (s.passed != 1 || s.left) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|orb_passed\n"); return 28;}
        reset(); jc::AddOrb(0x11, 20.f, 1.f, 0.f, 1000);
        {alignas(16) U8 bullet[0x100]{}; const int orbId = quest_jiahao::PhantomOrbBullet, other = quest_jiahao::BlackMoonWaveBullet; const UP h = 0x11;
            memcpy(bullet + BulletParamId, &other, 4); memcpy(bullet + BulletHandle, &h, 8); memcpy(bullet + BulletPosition, near1, 12);
            Track(reinterpret_cast<UP>(bullet), 1100); if (jc::orbs[0].seen) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|track_other\n"); return 29;}
            memcpy(bullet + BulletParamId, &orbId, 4);
            Track(reinterpret_cast<UP>(bullet), 1100); if (jc::orbs[0].seen != 1100 || !Near(jc::orbs[0].x, 1.f)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|track_orb\n"); return 30;}}
        reset(); jc::orbSeenLogs.store(0);}
    // dual-wield: separate R/L probes, L-wave reroll, and lateral separation only when both hands are active
    probes = {}; holds = {}; holdLast.store(0);
    {const float r0[12] = {0, 0, 0, 5.8f, 0, 0, 0, 6.5f, 0, 0, 0, 7.2f}, r1[12] = {0, 0, 0, 5.8f, 0, 0, 0, 5.5f, 0, 0, 0, 7.2f};
     const float l0[12] = {0, 0, 0, 4.2f, 0, 0, 0, 6.5f, 0, 0, 0, 7.2f}, l1[12] = {0, 0, 0, 4.2f, 0, 0, 0, 5.5f, 0, 0, 0, 7.2f};
     float d[3]{}, mid[3]{}; bool dual = true;
     Record(0, 77, r0, 1000); Record(0, 77, r1, 1066);
     if (Swing(0, 77, d, 1100, mid, &dual) != 0 || dual || !Near(d[1], -1.f)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|dual_single\n"); return 31;}
     Record(1, 77, l0, 1000); Record(1, 77, l1, 1066);
     if (Swing(0, 77, d, 1100, mid, &dual) != 0 || !dual || !Near(mid[0], 5.8f)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|dual_r\n"); return 32;}
     Basis(m); if (!Near(DualShift(m, mid), DualSpreadM) || !Near(m[3], 5.f + DualSpreadM) || !Near(m[7], 6.f) || !Near(m[11], 7.f)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|dual_shift_r\n"); return 33;}
     if (Swing(1, 77, d, 1100, mid, &dual) != 0 || !dual || !Near(mid[0], 4.2f)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|dual_l\n"); return 34;}
     Basis(m); if (!Near(DualShift(m, mid), DualSpreadM) || !Near(m[3], 5.f - DualSpreadM) || !Near(m[7], 6.f) || !Near(m[11], 7.f)) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|dual_shift_l\n"); return 35;}
     alignas(16) U8 bullet[0x100]{}; const int waveL = quest_jiahao::BlackMoonWaveBulletL; const UP h = 0x2234567;
     memcpy(bullet + BulletParamId, &waveL, 4); memcpy(bullet + BulletHandle, &h, 8);
     const float dv[3] = {o0[0], o0[1], 0.f}; Keep(h, dv, 1000);
     Basis(m); Reroll(m, reinterpret_cast<UP>(bullet), 1100); Axis(m, true, a);
     if (!Near(std::fabs(a[0]), o0[0]) || !Near(std::fabs(a[1]), o0[1])) {printf("JIAHAO_SPAWN_FIXTURE_FAIL|reroll_wave_l\n"); return 36;}}
    probes = {}; holds = {}; holdLast.store(0); frames.store(0); frameLogs.store(0); fileLines.store(0); fileHeaded.store(false);
    return 0;
}
#endif
}
