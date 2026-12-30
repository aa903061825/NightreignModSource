#pragma once
#include <cmath>
// 玩家复制体 (首用: 隐士 ◆魔女幻步; 可复用):
//  - c0000 玩家外观 NPC (CSDebugChrCreator + Detach, sinner_native), 复制本机/队友外观 (ChrAsm POD + 衣柜实际护具行),
//    手上不拿武器 (L/R 0..2 = 110000), 其余武器格照抄 (技艺武器挂点 5xxx 与本体一致).
//  - 播放任意 TAE 动作 (AnimeTest, 自带位移). 动作里会自己生效的事件 (子弹/SpEffect/魔法/镜头) 在 TAE 里剥掉,
//    改由 Script 按时间以玩家身份从复制体挂点发弹 (自组发弹请求, 攻击来源 = Kit.bulletSource, 带武器攻击力; 法术走原生魔法发弹,
//    带魔法 ID 与其分类标签, 与本体施法吃同样的增伤) 或给玩家挂 SpEffect.
//  - 最后一步之后 fadeTailMs 即淡出 (不晚于 fadeAtMs); 本机常驻一个隐身的备用体, 用时立刻现身.
//  - 队友端只播放动作 (bulletOwner = 0), 子弹由施法者本机发出.
//  - 复制体起不来时, 脚本改从玩家自己的挂点跑 (orphan), 效果不丢.
namespace player_clone {
namespace SN = sinner_native;

// ---- Natives (NR 9545e873) ----
inline constexpr UP kDmyMatrixRva = 0x3CF760u;   // bool (chr, const int* dmy, Mat4* out): chr->vt[0x4b8](out, dmy, 1) > 0
inline constexpr UP kMatrixEulerRva = 0x600690u; // Vec4* (Vec4* outEuler, const Mat4*)
inline constexpr UP kChrMatrixRva = 0x3D1290u;   // Mat4* (chr, Mat4* out): [chr+0x60]+0x240 world matrix
// Shot request = what 0x397250 builds, but with the attack source chosen: 0x397250 hard-codes source 16 (none), so
// the bullet carries no weapon stats and every weapon-scaled AtkParam does 0 (in game).
// Source = the native TAE event byte (0x416D10: 1 -> -1 right hand, 2 -> -2 left hand, 3..6 -> 6..9); ChrAsm slot
// [+0x670]+0x9C+source*4 (0x3818C0). Cocktail casts (Type 64 byte 0xD / Type 2 byte 0x13 = 3) use source 6.
// 0x384340 fills request +0x1C with that weapon's four stat floats (PlayerIns vt+0x218); 0x383D20 shoots through the
// player path 0x4B77C0 (create packet when params +0x44 bit 3).
inline constexpr UP kShotEmitterRva = 0x4B1B90u;   // void* (chr+0x338, int 0, chr)
inline constexpr UP kShotInitRva = 0x383AC0u;      // req* (req, chr)
inline constexpr UP kShotBehaviorRva = 0x384340u;  // (req, BehaviorParam id, int source, int sourceRaw, U8 flag42, U8 hand43)
// flag42 (request +0x42 -> params +0x44 bit 2 -> create request +0x168, 0x17F0CB4): 1 = an item attack, settled with the AtkParam's own flat values (0x6C4896), as every SpEffect-fired
// bullet (0x3976B1); 0 = a weapon attack, and with source 16 a flat row then does 0. `fixed` below ( 落叶丹恩's shockwave: seen in game, no damage).
inline constexpr UP kShotPoseRva = 0x384130u;      // (req, const Vec4* pos, const Vec4* euler)
inline constexpr UP kShotFireRva = 0x383D20u;      // bool (req, emitter)
inline constexpr UP kShotFreeRva = 0x383BA0u;      // (req)
inline constexpr UP kSourceWeaponRva = 0x66CDE0u;  // int (chr, source): PlayerIns vt+0x250, weapon id or -1
// A spell's shot (TAE Type 64 CastHighlightedMagic -> 0x3953C0): request +0xC = Magic id, so the hit carries the
//Magic row's subCategory tags  like a real cast.
// Bullet = Magic.refId[slot] (slot 0-based, refCategory 1); emitter key 1000001 + 10*slot (0x397BC0).
// Its FP/stamina costs (+0xB4..+0xCF, paid in 0x384A30) are cleared: the clone's cast is free.
inline constexpr UP kShotMagicRva = 0x384800u;     // (req, Magic id, int slot, int source)
inline constexpr std::size_t kShotReqBytes = 0x100u;   // 0x397250 keeps it in 0xD0 bytes of stack
//the clone is a PlayerIns, its capsule is the player's (NpcParam hit radius
// 0.01 does not reach it), and the parked clone follows the owner hidden. Native death's switch: 0x39CD80(ctrl, 0)
// sets Controller+0xF8 bit0 (filter layer 35 -> 1, terrain only), 0x3A0970(ctrl) applies the pending filter.
// Other characters walk through; the clone still stands on the ground.
inline constexpr UP kHitEnableRva = 0x39CD80u;        // (ctrl, U8 enable)
inline constexpr UP kCollisionRefreshRva = 0x3A0970u; // (ctrl)
inline constexpr UP kPlayerCtrlVtable = 0x2C0A898u;
struct NativeGuard { UP rva; std::array<U8, 24> bytes; };
inline constexpr NativeGuard kGuards[] = {
    {kDmyMatrixRva, {0x48,0x83,0xec,0x28,0x4d,0x8b,0xd0,0x48,0x8d,0x44,0x24,0x30,0x48,0x89,0x44,0x24,0x38,0x8b,0x02,0x89,0x44,0x24,0x30,0x48}},
    {kMatrixEulerRva, {0x48,0x8b,0xc4,0x48,0x89,0x58,0x18,0x55,0x48,0x8d,0x68,0xd8,0x48,0x81,0xec,0x20,0x01,0x00,0x00,0x0f,0x29,0x70,0xe8,0x48}},
    {kChrMatrixRva, {0x48,0x8b,0x41,0x60,0x0f,0x10,0x80,0x40,0x02,0x00,0x00,0x0f,0x10,0x88,0x50,0x02,0x00,0x00,0x0f,0x29,0x02,0x0f,0x10,0x80}},
    {kShotEmitterRva, {0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x55,0x56,0x57,0x48,0x83,0xec,0x20,0x49,0x8b,0xe8,0x8b,0xda,0x48,0x8b}},
    {kShotInitRva, {0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x48,0x89,0x11,0x48,0xc7,0x41,0x08,0xff,0xff,0xff,0xff,0xc7,0x41,0x10,0xff}},
    {kShotBehaviorRva, {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x41,0x54,0x41,0x57,0x48,0x83,0xec,0x50}},
    {kShotPoseRva, {0x48,0x8b,0xc4,0x53,0x48,0x81,0xec,0xc0,0x00,0x00,0x00,0x0f,0x29,0x70,0xe8,0x48,0x8b,0xd9,0x0f,0x29,0x78,0xd8,0x44,0x0f}},
    {kShotFireRva, {0x48,0x89,0x5c,0x24,0x18,0x48,0x89,0x7c,0x24,0x20,0x55,0x48,0x8d,0x6c,0x24,0xa0,0x48,0x81,0xec,0x60,0x01,0x00,0x00,0x48}},
    {kShotFreeRva, {0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x48,0x8b,0x89,0x98,0x00,0x00,0x00,0x48,0x85,0xc9,0x74,0x2b,0x8b,0x41,0x18}},
    {kSourceWeaponRva, {0x8d,0x42,0x06,0x83,0xf8,0x15,0x77,0x0c,0x48,0x8b,0x89,0x70,0x06,0x00,0x00,0xe9,0xcc,0x4a,0xd1,0xff,0xb8,0xff,0xff,0xff}},
    {kShotMagicRva, {0x48,0x89,0x5c,0x24,0x08,0x44,0x89,0x44,0x24,0x18,0x89,0x54,0x24,0x10,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41}},
    {kHitEnableRva, {0x44,0x8b,0x81,0xf8,0x00,0x00,0x00,0x41,0x8b,0xc0,0x83,0xe0,0xfe,0x41,0x83,0xc8,0x01,0x84,0xd2,0x44,0x0f,0x45,0xc0,0x44}},
    {kCollisionRefreshRva, {0x40,0x56,0x48,0x83,0xec,0x40,0x48,0x83,0x79,0x28,0x00,0x48,0x8b,0xf1,0x0f,0x84,0x35,0x01,0x00,0x00,0x48,0x8b,0x49,0x10}},
};
inline constexpr int kSourceNone = 16;          // what 0x397250 passes: no weapon
inline constexpr int kSourceTechnique = 6;      // cocktail casts (technique weapon)
struct alignas(16) Mat4 { float m[4][4]; };   // row-major, translation in row 3

inline int g_abi = -1;   // -1 unchecked, 0 ok, else the first failing rva / 1
inline bool AbiOk() noexcept {
    if (g_abi < 0) {
        UP bad = SN::Abi();
        if (!bad) {
            __try {
                for (const auto& g : kGuards) if (!SN::Same(g.rva, g.bytes.data(), g.bytes.size())) { bad = g.rva; break; }
            } __except (EXCEPTION_EXECUTE_HANDLER) { bad = 1; }
        }
        g_abi = bad ? static_cast<int>(bad) : 0;
        if (bad) Log("PLAYER_CLONE_ABI_OFF|rva=%llx", static_cast<unsigned long long>(bad));
    }
    return g_abi == 0;
}

// ---- Poses & emission ----
inline bool Finite3(const SN::Position& r) noexcept { return std::isfinite(r.x) && std::isfinite(r.y) && std::isfinite(r.z); }
inline bool MatrixPose(const Mat4& m, SN::Position& pos, SN::Position& rot) noexcept {
    pos = {m.m[3][0], m.m[3][1], m.m[3][2], 1.0f};
    alignas(16) SN::Position e{};
    __try { Fn<SN::Position*(__fastcall*)(SN::Position*, const Mat4*)>(kMatrixEulerRva)(&e, &m); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    rot = {e.x, e.y, e.z, 1.0f};
    return SN::Finite(pos) && Finite3(rot);
}
inline bool DmyPose(UP chr, int dmy, SN::Position& pos, SN::Position& rot) noexcept {
    if (!chr || dmy < 0) return false;
    alignas(16) Mat4 m{};
    const int id = dmy;
    bool ok = false;
    __try { ok = Fn<bool(__fastcall*)(void*, const int*, Mat4*)>(kDmyMatrixRva)(reinterpret_cast<void*>(chr), &id, &m); }
    __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    return ok && MatrixPose(m, pos, rot);
}
inline bool RootPose(UP chr, float lift, SN::Position& pos, SN::Position& rot) noexcept {
    if (!chr) return false;
    alignas(16) Mat4 m{};
    __try { Fn<Mat4*(__fastcall*)(void*, Mat4*)>(kChrMatrixRva)(reinterpret_cast<void*>(chr), &m); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (!MatrixPose(m, pos, rot)) return false;
    pos.y += lift;
    return true;
}
// Where a TAE dmy of `chr` is: the dmy itself (5xxx = technique weapon), else the body dmy with the same local id,
// else the root (+1.2 m unless a ground point 900). 0 = dmy, 1 = body dmy, 2 = root.
inline int SourcePose(UP chr, int dmy, SN::Position& pos, SN::Position& rot) noexcept {
    if (DmyPose(chr, dmy, pos, rot)) return 0;
    if (dmy >= 1000 && DmyPose(chr, dmy % 1000, pos, rot)) return 1;
    return RootPose(chr, (dmy % 1000) == 900 ? 0.0f : 1.2f, pos, rot) ? 2 : -1;
}
// A bullet owned by `owner` (the local player), emitted at pos with Euler rot: its hits, target, FP rules, network
// copy and attack power (the weapon in `source`) are the player's own.
// What the request ended up with: effective source (+0x38; a spell whose weapon check fails falls back to 16),
// weapon id, its four stat floats (+0x1C), Magic id (+0xC) and bullet id (+0x18).
struct ShotInfo { int src{kSourceNone}; int weapon{-1}; int magic{-1}; int bullet{-1}; float stat[4]{}; };
// magicSlot < 0: BehaviorParam_PC shot (id = behavior); else a spell's shot (id = Magic row, bullet = refId[magicSlot]).
inline bool EmitAsPlayerEx(UP owner, U32 id, int magicSlot, const SN::Position& pos, const SN::Position& rot, int source,
                           ShotInfo* info, bool fixed = false) noexcept {
    if (!owner || !id || !SN::Finite(pos) || !Finite3(rot) || magicSlot > 9) return false;
    if (source < -6 || source > 15) source = kSourceNone;
    __try {
        if (Read<UP>(owner) != imageBase + SN::PlayerVtable || Read<UP>(owner + 0x100) != owner) return false;
        const int key = magicSlot < 0 ? 0 : 1000001 + 10 * magicSlot;
        void* const emitter = Fn<void*(__fastcall*)(UP, int, UP)>(kShotEmitterRva)(owner + 0x338, key, owner);
        if (!emitter) return false;
        alignas(16) U8 req[kShotReqBytes]{};
        alignas(16) SN::Position p{pos.x, pos.y, pos.z, 1.0f};
        alignas(16) SN::Position r{rot.x, rot.y, rot.z, 1.0f};
        Fn<void*(__fastcall*)(void*, UP)>(kShotInitRva)(req, owner);
        if (magicSlot < 0) {
            Fn<void(__fastcall*)(void*, U32, int, int, U8, U8)>(kShotBehaviorRva)(req, id, source, source, fixed ? 1 : 0, 0xFF);
        } else {
            Fn<void(__fastcall*)(void*, U32, int, int)>(kShotMagicRva)(req, id, magicSlot, source);
            memset(req + 0xB4, 0, 0xD0 - 0xB4);
        }
        Fn<void(__fastcall*)(void*, const SN::Position*, const SN::Position*)>(kShotPoseRva)(req, &p, &r);
        *reinterpret_cast<std::uint16_t*>(req + 0x40) = 0x0101;
        *reinterpret_cast<std::int32_t*>(req + 0x44) = 0;
        const int src = *reinterpret_cast<const std::int32_t*>(req + 0x38);
        if (info) {
            info->src = src;
            info->weapon = src < -6 || src > 15 ? -1 : Fn<int(__fastcall*)(UP, int)>(kSourceWeaponRva)(owner, src);
            info->magic = *reinterpret_cast<const std::int32_t*>(req + 0x0C);
            info->bullet = *reinterpret_cast<const std::int32_t*>(req + 0x18);
            memcpy(info->stat, req + 0x1C, sizeof(info->stat));
        }
        const bool ok = Fn<bool(__fastcall*)(void*, void*)>(kShotFireRva)(req, emitter);
        Fn<void(__fastcall*)(void*)>(kShotFreeRva)(req);
        return ok;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool EmitAsPlayer(UP owner, U32 behaviorId, const SN::Position& pos, const SN::Position& rot, int source,
                         ShotInfo* info = nullptr, bool fixed = false) noexcept {
    return EmitAsPlayerEx(owner, behaviorId, -1, pos, rot, source, info, fixed);
}
inline bool EmitMagicAsPlayer(UP owner, U32 magicId, int slot, const SN::Position& pos, const SN::Position& rot, int source,
                              ShotInfo* info = nullptr) noexcept {
    return slot >= 0 && EmitAsPlayerEx(owner, magicId, slot, pos, rot, source, info);
}

// ---- Scripts ----
enum : U8 { kStepBullet = 1, kStepEffect = 2, kStepMagic = 3 };
struct Step {
    std::uint16_t ms;   // from the action start
    U8 kind;
    std::int32_t dmy;   // kStepBullet/kStepMagic: TAE dmy (5000 + dmy for technique-weapon sources)
    U32 id;             // BehaviorParam_PC (bullet), Magic (magic: what TAE Type 64 casts) or SpEffectParam (effect, on the owner)
    float fwd;          // metres along the facing added to the source point
    U8 slot;            // kStepMagic: Magic refId slot (0-based, = TAE Type 64 byte 8)
};
inline constexpr int kMaxSteps = 20;   // 魔火圣 = 8 volleys x 2 slots; + 3 元素超载 storm slots (stepsDone is a U32 mask)
struct Script {
    U32 action;               // TAE animation id (AnimeTest)
    std::uint16_t fadeAtMs;   // recall mist from here
    U8 stepN;
    Step steps[kMaxSteps];
};

// ---- What a kind of clone is made of ----
struct Kit {
    U32 npc, think;
    U32 protectSp, spiritSp, hideSp, summonMistSp, recallMistSp, fadeFirst, fadeLast;
    U32 defaultCharaInit;
    U32 fallbackAction1, fallbackAction2;   // played when the script's action is not in the behavior
    std::uint16_t fadeHoldMs;               // recall mist -> gone / parked
    std::uint16_t fadeTailMs;               // recall mist this long after the last step (script fadeAtMs = upper bound)
    int bulletSource;                       // attack source for bullet steps (kSourceTechnique for cocktails)
    const char* tag;
    int rightBlade{}; // optional visual override for a drawn skill blade; -1 = the hands as they are
    float swordTargetYaw{}; // attack axis, independent of the authored yaw offset
    bool (*defer)(UP, std::uint64_t, const Step&, const SN::Position&, const SN::Position&) noexcept {};
};

enum class Phase : U8 { None = 0, Parked = 1, Casting = 2, Fading = 3, Orphan = 4, Retiring = 5 };
struct Slot {
    Phase phase{Phase::None};
    UP world{}, actor{};
    std::uint64_t handle{}, ownerSteam{};
    UP bulletOwner{};            // local player for our own casts; 0 = play only
    const Script* script{};
    U32 actionId{};
    bool actionConfirmed{}, ephemeral{};
    std::uint64_t phaseAtMs{}, castAtMs{}, actAtMs{}, retryAtMs{}, lastSyncMs{}, nextSpawnTryMs{};
    U32 stepsDone{}, emitted{}, fellBack{};
    std::uint32_t lastLookHash{};
    SN::Position castPos{};
    float castYaw{};
    float parkProbeY{};          // owner height at the last parked-spawn probe (spawn only once the owner has landed)
    bool parkProbe{};
};

// A clone that died (fell off the map edge on the way in, ...) still resolves; it must not be reused.
inline bool Dead(const SN::Reading& r) noexcept { return r.valid && r.maximumHp && r.hp == 0; }

// ---- Pose trail (where and how the owner stood a moment ago) ----
struct Trail {
    struct Sample { std::uint64_t ms; SN::Position p; float yaw; };
    std::array<Sample, 24> s{};
    U32 n{}, head{};
    void Clear() noexcept { n = 0; head = 0; }
    void Push(std::uint64_t now, UP chr) noexcept {
        if (!chr) return;
        const SN::Position p = SN::CurrentPoint(chr);
        if (!SN::Finite(p)) return;
        const float yaw = SN::Yaw(chr);
        if (!std::isfinite(yaw)) return;
        if (n && s[(head + s.size() - 1) % s.size()].ms == now) return;
        s[head] = {now, p, yaw};
        head = static_cast<U32>((head + 1) % s.size());
        if (n < s.size()) ++n;
    }
    // Newest sample at or before `ms` (else the oldest one).
    bool At(std::uint64_t ms, SN::Position& p, float& yaw) const noexcept {
        if (!n) return false;
        const Sample* pick = nullptr;
        for (U32 i = 0; i < n; ++i) {
            const Sample& x = s[(head + s.size() - 1 - i) % s.size()];
            pick = &x;
            if (x.ms <= ms) break;
        }
        p = pick->p; yaw = pick->yaw;
        return true;
    }
};

// ---- Look ----
inline U32 ReadCharaInit(UP player, U32 fallback) noexcept {
    if (!player) return fallback;
    __try {
        const UP pgd = Read<UP>(player + 0x5A0);
        if (!pgd) return fallback;
        const std::int32_t skin = Read<std::int32_t>(pgd + 0x868, -1);
        const std::int32_t ci = skin > -1 ? skin : Read<std::int32_t>(pgd + 0xE8, -1);
        if (ci > 0 && ci < 1000000) return static_cast<U32>(ci);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return fallback;
}

// ChrAsm layout (0x130 bytes, verified in 0x3820F0 / 0x3817B0 / 0x3818C0 / 0xADA590):
//   +0x00 grip (0x66B060, TAE 712 at 0x412A95), +0x04 left and +0x08 right active slot (0x381220 -> 0x4CD79E).
//   Copy the leading pair only for Echo Release. Bare and technique clones keep their own grip and left slot.
//   +0x1C..+0x9B (0x80 B): 32 ref-counted CSItemHandle smart pointers (AddRef 0x69FA70 / Release 0x69FAF0) — NEVER raw-memcpy!
//   +0x9C..+0x11B (0x80 B): plain POD weapon (+0x9C..+0xDB; L0 R0 L1 R1 L2 R2 first) & armor (+0xDC..+0xEB) param IDs
//   +0x11C..+0x123 (8 B): plain POD HeadOverride / SetOverride
//   +0x124..+0x129 (6 B): plain POD flags
inline constexpr std::size_t kChrAsmPod1Off = 0x08u, kChrAsmPod1Len = 0x14u;   // [0x08, 0x1C)
inline constexpr std::size_t kChrAsmPod2Off = 0x9Cu, kChrAsmPod2Len = 0x8Eu;   // [0x9C, 0x12A)
inline constexpr std::int32_t kUnarmed = 110000;
// Every PlayerIns has the native updater for them (PlayerIns+0x628, made at 0x672748, reads this ChrAsm) that puts the
// talismans' effects on its own body: a parked, hidden clone of someone with 亲爱的星尘 (8530102 -> 8530103 every 15 s ->
// Bullet 40000010 x9) stood in the open under a ring of nine blades. A clone's hits are its owner's, it needs none.
inline constexpr std::size_t kTalismanOff = 0xF0u;
inline constexpr int kTalismanSlots = 5;

inline void CopyChrAsmVisualPod(UP dstAsm, const U8* asmBuf, bool echo=false) noexcept {
    if (echo) memcpy(reinterpret_cast<void*>(dstAsm), asmBuf, kChrAsmPod1Off);
    memcpy(reinterpret_cast<void*>(dstAsm + kChrAsmPod1Off), asmBuf + kChrAsmPod1Off, kChrAsmPod1Len);
    memcpy(reinterpret_cast<void*>(dstAsm + kChrAsmPod2Off), asmBuf + kChrAsmPod2Off, kChrAsmPod2Len);
}

inline std::uint32_t HashLook(const U8* asmBuf, const std::int32_t eff[4], U8 sex, float hTarget, bool echo=false) noexcept {
    std::uint32_t h = 2166136261u;
    auto mix = [&](U8 b) { h ^= b; h *= 16777619u; };
    for (int i = 0; i < 4; ++i) {
        const U32 v = static_cast<U32>(eff[i]);
        mix(U8(v)); mix(U8(v >> 8)); mix(U8(v >> 16)); mix(U8(v >> 24));
    }
    for (std::size_t i = echo ? 0 : kChrAsmPod1Off; i < kChrAsmPod1Off + kChrAsmPod1Len; ++i) mix(asmBuf[i]);
    for (std::size_t i = 0x9Cu; i < 0xDCu; ++i) mix(asmBuf[i]);
    mix(sex);
    U32 hf = 0;
    memcpy(&hf, &hTarget, 4);
    mix(U8(hf)); mix(U8(hf >> 8)); mix(U8(hf >> 16)); mix(U8(hf >> 24));
    return h ? h : 1u;
}

// Copies what the source looks like: the protector rows it actually shows (wardrobe included, srcPlayer+0x678 slots),
// body type, height; hands and talisman slots empty.
inline void CloneHands(U8* asmBuf,int rightBlade) noexcept {
    memset(asmBuf+kTalismanOff,0xFF,4*kTalismanSlots);
    if(rightBlade<0)return;   // 残影释放: the owner's own weapons
    for(int i=0;i<6;++i){
        const int id=kUnarmed;
        memcpy(asmBuf+kChrAsmPod2Off+i*4,&id,4);
    }
    if(rightBlade>0)memcpy(asmBuf+kChrAsmPod2Off+4*kSourceTechnique,&rightBlade,4);
}
inline bool SyncLook(Slot& c, UP srcPlayer, bool force,int rightBlade=0) noexcept {
    if (!c.actor || !srcPlayer) return false;
    __try {
        if (Read<UP>(c.actor) != imageBase + SN::PlayerVtable || Read<UP>(srcPlayer) != imageBase + SN::PlayerVtable) return false;
        const UP srcPgd = Read<UP>(srcPlayer + 0x5A0);
        const UP dstPgd = Read<UP>(c.actor + 0x5A0);
        const UP srcAsm = Read<UP>(srcPlayer + 0x670);
        const UP dstAsm = Read<UP>(c.actor + 0x670);
        const UP srcRes = Read<UP>(srcPlayer + 0x678);
        if (!srcPgd || !dstPgd || !srcAsm || !dstAsm || !srcRes || srcAsm == dstAsm || srcPgd == dstPgd) return false;

        alignas(16) U8 asmBuf[0x130]{};
        memcpy(asmBuf, reinterpret_cast<const void*>(srcAsm), sizeof asmBuf);
        CloneHands(asmBuf,rightBlade);

        std::int32_t eff[4]{-1, -1, -1, -1};
        int validEff = 0;
        for (int s = 0; s < 4; ++s) {
            const std::int32_t id = Read<std::int32_t>(srcRes + static_cast<UP>(s + 1) * 0x38 + 0x28, -1);
            if (id >= -1 && id <= 99999999) {
                eff[s] = id;
                if (id > 0) ++validEff;
            }
        }
        const U8 sex = Read<U8>(srcPgd + 0xBE, 0);
        const float hTarget = Read<float>(srcPlayer + 0x6B8, 1.0f);
        const float hEff = Read<float>(srcPlayer + 0x6A4, 1.0f);

        const std::uint32_t lookHash = HashLook(asmBuf, eff, sex, hTarget, rightBlade<0);
        if (!force && lookHash == c.lastLookHash) return true;
        if (validEff > 0) {
            memcpy(asmBuf + 0xDC, eff, sizeof eff);
            const std::int32_t off = -1;
            memcpy(asmBuf + 0x11C, &off, 4);   // HeadOverride
            memcpy(asmBuf + 0x120, &off, 4);   // SetOverride
        }
        CopyChrAsmVisualPod(dstPgd + 0x270u, asmBuf, rightBlade<0);
        CopyChrAsmVisualPod(dstAsm, asmBuf, rightBlade<0);
        *reinterpret_cast<volatile U8*>(dstPgd + 0xBE) = sex;
        if (std::isfinite(hTarget) && hTarget >= 0.4f && hTarget <= 2.0f) *reinterpret_cast<volatile float*>(c.actor + 0x6B8) = hTarget;
        if (std::isfinite(hEff) && hEff >= 0.4f && hEff <= 2.0f) *reinterpret_cast<volatile float*>(c.actor + 0x6A4) = hEff;
        c.lastLookHash = lookHash;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Only the two wardrobe body effects, not the other resident
// passives. Each of the ten heroes has a different body row. Hidden copies
// still run the native armor updater (0x5001D0), so check again while parked.
inline constexpr U32 CostumeEffect(int body) noexcept {
    if (body<99000000 || body>=100000000) return 0;
    return body%100000==63600 ? 41003331u : body%100000==65100 ? 41003332u : 0u;
}
inline void DressEffects(UP actor, bool visible) noexcept {
    if (!actor || actor==LocalPlayer()) return;
    __try {
        const UP a=visible?Read<UP>(actor+0x670):0;
        const U32 wanted=a?CostumeEffect(Read<int>(a+0xE0,-1)):0;
        for(U32 effect : {41003331u,41003332u}) {
            const bool has=SN::HasEffect(actor,effect);
            if(wanted==effect) { if(!has) SN::ApplyHere(actor,effect); }
            else if(has) (void)SN::RemoveEffect(actor,effect);
        }
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
}
// ---- Life ----
inline void ClearHideAndFade(const Kit& k, UP actor) noexcept {
    if (!actor) return;
    (void)SN::RemoveEffect(actor, k.hideSp);
    DressEffects(actor,true);
    (void)SN::RemoveEffect(actor, k.recallMistSp);
    for (U32 id = k.fadeFirst; id && id <= k.fadeLast; ++id) {
        if (SN::HasEffect(actor, id)) (void)SN::RemoveEffect(actor, id);
    }
}

// True when the clone's character hit is off (switched now or already). Runs every tick: native code may switch it back.
inline bool NoCharacterHit(const Kit& k, UP actor) noexcept {
    __try {
        if (!actor || Read<UP>(actor) != imageBase + SN::PlayerVtable) return false;
        const UP ctrl = Read<UP>(actor + 0x60);
        if (!ctrl || Read<UP>(ctrl) != imageBase + kPlayerCtrlVtable || Read<UP>(ctrl + 0x10) != actor || !Read<UP>(ctrl + 0x28)) return false;
        const U32 before = Read<U32>(ctrl + 0xF8);
        if (before & 1u) return true;
        Fn<void(__fastcall*)(void*, U8)>(kHitEnableRva)(reinterpret_cast<void*>(ctrl), 0);
        Fn<void(__fastcall*)(void*)>(kCollisionRefreshRva)(reinterpret_cast<void*>(ctrl));
        static UP s_logged{}; static U32 s_count{};
        if (s_logged != actor) { s_logged = actor; s_count = 0; }
        if (++s_count <= 4) Log("%s_CLONE_NO_HIT|chr=%p|flags=%08X->%08X|n=%u", k.tag, reinterpret_cast<void*>(actor), before, Read<U32>(ctrl + 0xF8), s_count);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// A rejected delete for a still-owned actor is not permission to forget or recycle it.
// Keep just its identity for the next update. Never use a cached manager after an unload.
inline bool Destroy(const Kit& k, Slot& c, UP world, const char* why) noexcept {
    if (c.actor) {
        bool owned = false;
        const bool deleted = world && world == c.world && SN::Delete(world, c.actor, c.handle, &owned);
        const bool retry = !world || (owned && !deleted);
        if (c.phase != Phase::Retiring || !retry)
            Log("%s_CLONE_DEL|chr=%p|why=%s|deleted=%u|peer=%llx|phase=%u|owned=%u|retry=%u", k.tag,
                reinterpret_cast<void*>(c.actor), why, unsigned(deleted), c.ownerSteam, unsigned(c.phase), unsigned(owned), unsigned(retry));
        if (retry) {
            c = Slot{Phase::Retiring, c.world, c.actor, c.handle, c.ownerSteam};
            return false;
        }
    }
    const std::uint64_t nextTry = c.nextSpawnTryMs;
    c = Slot{};
    c.nextSpawnTryMs = nextTry;
    return true;
}

inline bool Spawn(const Kit& k, Slot& c, UP world, UP srcPlayer, std::uint64_t ownerSteam, bool hidden, bool ephemeral,
                  U32 map, const SN::Position& at, float yaw, std::uint64_t now) noexcept {
    if (!AbiOk() || !world || !srcPlayer || !SN::Finite(at)) return false;
    const U32 profile = ReadCharaInit(srcPlayer, k.defaultCharaInit);
    alignas(16) U8 init[SN::InitBytes];
    SN::Fill(init, k.npc, k.think, profile, map, at, yaw);
    UP chr = 0;
    __try { chr = SN::Create(world, init); }
    __except (EXCEPTION_EXECUTE_HANDLER) { chr = 0; }
    if (!chr) {
        c.nextSpawnTryMs = now + 2000u;
        Log("%s_CLONE_SPAWN_FAIL|why=create_null|map=%08x|profile=%u", k.tag, map, profile);
        return false;
    }
    UP held = 0;
    const bool shape = (chr != LocalPlayer()) && (Read<UP>(chr) == imageBase + SN::PlayerVtable) &&
                       Read<UP>(chr + 0x5A0) && (Read<UP>(chr + 0x5A0) != LocalData());
    const bool detached = shape && SN::Detach(chr, held);
    if (!detached) {
        if (chr != LocalPlayer()) (void)SN::Delete(world, chr, Read<std::uint64_t>(chr + 8));
        c.nextSpawnTryMs = now + 2000u;
        Log("%s_CLONE_SPAWN_FAIL|why=%s|chr=%p", k.tag, shape ? "detach" : "shape", reinterpret_cast<void*>(chr));
        return false;
    }
    c = Slot{};
    c.world = world;
    c.actor = chr;
    c.handle = Read<std::uint64_t>(chr + 8);
    c.ownerSteam = ownerSteam;
    c.ephemeral = ephemeral;
    c.phase = hidden ? Phase::Parked : Phase::Casting;
    c.phaseAtMs = now;
    c.lastSyncMs = now;
    c.castPos = at;
    c.castYaw = yaw;
    __try {
        SN::ApplyHere(chr, k.spiritSp);
        SN::ApplyHere(chr, k.protectSp);
        if (hidden) SN::ApplyHere(chr, k.hideSp);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    (void)NoCharacterHit(k, chr);
    const auto r = SN::ReadActor(world, chr);
    if (r.valid && r.aiKnown && r.aiEnabled) (void)SN::Ai(r.identity, false);
    (void)SyncLook(c, srcPlayer, true,k.rightBlade);
    if (hidden) DressEffects(chr,false);
    Log("%s_CLONE_SPAWN|chr=%p|handle=%llx|profile=%u|map=%08x|hidden=%u|eph=%u|peer=%llx",
        k.tag, reinterpret_cast<void*>(chr), c.handle, profile, map, unsigned(hidden), unsigned(ephemeral), ownerSteam);
    return true;
}

inline U32 PickAction(const Kit& k, const SN::Identity& t, const Script* sc) noexcept {
    if (!t.behavior) return sc ? sc->action : k.fallbackAction1;
    const U32 tries[3] = {sc ? sc->action : 0u, k.fallbackAction1, k.fallbackAction2};
    for (U32 a : tries) if (a && SN::ActionIndex(t.behavior, a) >= 0) return a;
    return 0;
}

inline bool StartAction(const Kit& k, Slot& c, const SN::Reading& r, UP source=0) noexcept {
    if(k.rightBlade){
        // Keep hidden until the equipment view and the actual AnimeTest action
        // are ready. Retry with the same transform, without replaying the mist.
        if(!source||!SyncLook(c,source,false,k.rightBlade))return false;
        const UP a=Read<UP>(c.actor+0x670),res=Read<UP>(c.actor+0x678);
        if(!a||!res||Read<int>(a+kChrAsmPod2Off+kSourceTechnique*4)!=k.rightBlade)return false;
        const int actual=Fn<int(__fastcall*)(UP,int)>(kSourceWeaponRva)(c.actor,kSourceTechnique);
        if(actual!=k.rightBlade){
            if(!c.lastLookHash)return false;
            Log("BLIND_WEAPON_WAIT|actor=%p|wanted=%d|technique=%d",reinterpret_cast<void*>(c.actor),k.rightBlade,actual);
            c.lastLookHash=0;return false;
        }
        c.actionId=PickAction(k,r.identity,c.script);
        if(!c.actionId)return false;
        (void)SN::WarpTo(r.identity,c.castPos,SN::Position{0.f,c.castYaw,0.f,0.f});
        if(!SN::Action(r.identity,c.actionId))return false;
        Log("BLIND_READY|actor=%p|action=%u|technique=%d|resource=%p",reinterpret_cast<void*>(c.actor),c.actionId,k.rightBlade,reinterpret_cast<void*>(res));
    }
    __try {
        ClearHideAndFade(k, c.actor);
        if (!SN::HasEffect(c.actor, k.spiritSp)) SN::ApplyHere(c.actor, k.spiritSp);
        if (!SN::HasEffect(c.actor, k.protectSp)) SN::ApplyHere(c.actor, k.protectSp);
        if (k.summonMistSp && !SN::HasEffect(c.actor, k.summonMistSp)) SN::ApplyHere(c.actor, k.summonMistSp);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    if(k.rightBlade)return true;
    const U32 a = PickAction(k, r.identity, c.script);
    c.actionId = a;
    return a && SN::Action(r.identity, a);
}

// Show the clone at `at` facing `yaw` and play the script. False = no clone: when the slot has a bullet owner, the
// script still runs, from the owner (Orphan).
inline bool Cast(const Kit& k, Slot& c, UP world, UP srcPlayer, std::uint64_t ownerSteam, UP bulletOwner, const Script* sc,
                 const SN::Position& at, float yaw, bool keepParked, U32 map, std::uint64_t now) noexcept {
    if (c.phase == Phase::Retiring) return false;
    if (c.actor && (c.world != world || SN::Resolve(world, c.handle) != c.actor) &&
        !Destroy(k, c, world, "stale_before_cast")) return false;
    if (c.actor) {
        const auto d = SN::ReadActor(world, c.actor);
        if ((!d.valid || Dead(d)) && !Destroy(k, c, world, d.valid ? "dead_before_cast" : "unreadable_before_cast")) return false;
    }
    bool have = c.actor != 0;
    if (!have && world && srcPlayer && SN::Finite(at)) have = Spawn(k, c, world, srcPlayer, ownerSteam, k.rightBlade>0, !keepParked, map, at, yaw, now);
    if (have) c.ephemeral = !keepParked;
    c.script = sc;
    c.bulletOwner = bulletOwner;
    c.ownerSteam = ownerSteam;
    c.castPos = at;
    c.castYaw = yaw;
    c.castAtMs = now;
    c.actAtMs = 0;
    c.stepsDone = 0;
    c.emitted = 0;
    c.fellBack = 0;
    c.phaseAtMs = now;
    c.retryAtMs = now + 50u;
    c.actionConfirmed = false;
    if (!have) {
        if(k.rightBlade){c.phase=Phase::None;return false;}
        c.phase = bulletOwner && sc ? Phase::Orphan : Phase::None;
        c.actAtMs = now;
        Log("%s_CLONE_ORPHAN|act=%u|owner=%p", k.tag, sc ? sc->action : 0u, reinterpret_cast<void*>(bulletOwner));
        return false;
    }
    c.phase = Phase::Casting;
    if (srcPlayer) (void)SyncLook(c, srcPlayer, false,k.rightBlade);
    const auto r = SN::ReadActor(world, c.actor);
    if (r.valid) {
        if (r.aiKnown && r.aiEnabled) (void)SN::Ai(r.identity, false);
        (void)SN::WarpTo(r.identity, at, SN::Position{0.0f, yaw, 0.0f, 0.0f});
        (void)SN::Place(c.actor, at);
        c.actionConfirmed = StartAction(k, c, r, srcPlayer);
        if (c.actionConfirmed) c.actAtMs = now;
    }
    Log("%s_CLONE_CAST|chr=%p|act=%u|ok=%u|pos=%.1f,%.1f,%.1f|yaw=%.2f|peer=%llx|bullets=%u",
        k.tag, reinterpret_cast<void*>(c.actor), c.actionId, unsigned(c.actionConfirmed),
        double(at.x), double(at.y), double(at.z), double(yaw), ownerSteam, unsigned(bulletOwner != 0));
    return true;
}

// Local target selected by the game. 0x45B4F3..0x45B59B and the native bullet
// target builder at 0x349696 use the active entry (0x757CA0) and its character
// handle (0x7551A0). Do not pick a nearby actor when the player is unlocked.
inline std::uint64_t LocalLockHandle() noexcept {
    const UP mgr = Read<UP>(imageBase + 0x3C13C48u);
    if (!mgr || !Read<U8>(mgr + 0x2830)) return 0;
    UP node = Read<UP>(mgr + 0x10);
    for (unsigned i = 0; node && i < 64; ++i, node = Read<UP>(node + 0x88)) {
        if (!(Read<U8>(node + 0x98) & 0x20u)) continue;
        const UP target = Read<UP>(node + 0x90);
        const auto h = target ? Read<std::uint64_t>(target + 0x80) : 0;
        return (h & 0xF0000000ull) == 0x10000000ull ? h : 0;
    }
    return 0;
}

inline bool FacePoint(const SN::Position& pos, const SN::Position& dst, float& yaw) noexcept {
    if (!SN::Finite(pos) || !SN::Finite(dst)) return false;
    const float x = dst.x - pos.x, z = dst.z - pos.z;
    if (x == 0.f && z == 0.f) return false;
    yaw = std::atan2(x, z);
    return true;
}

// Only hostile PlayerIns (invading sinners) are valid extra targets for cocktails.
// Blind Sword and other callers retain the existing EnemyIns-only rule.
inline bool FaceLockedEnemy(const SN::Position& pos, float& yaw, bool cocktail = false) noexcept {
    __try {
        const auto h = LocalLockHandle();
        const UP actor = h ? SN::Resolve(SN::World(), h) : 0;
        if (!actor || Read<std::uint64_t>(actor + 8) != h) return false;
        const UP vt = Read<UP>(actor);
        if (vt != imageBase + SN::EnemyVtable && !(cocktail && vt == imageBase + SN::PlayerVtable &&
            sinner_blight::IsSinner(SN::NpcRow(actor)))) return false;
        return FacePoint(pos, SN::CurrentPoint(actor), yaw);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// The 8020 slot 1 probe can become Lightning Rod under overload. The 1263593
// ring and its storm are caster-centred. The 8011 dash moves the muzzle via its
// animation, but neither of its instantaneous hit volumes needs a new yaw.
inline constexpr bool AimCocktailStep(const Step& s) noexcept {
    if (s.kind != kStepMagic) return false;
    switch (s.id) {
    case 8000u: case 8001u: case 8013u: case 1263591u: case 8022u: return s.slot == 0;
    case 8010u: case 8020u: case 1263592u: return s.slot <= 1;
    default: return false;
    }
}
inline constexpr bool AimCocktailCast(const Script& sc) noexcept {
    for (int i = 0; i < sc.stepN && i < kMaxSteps; ++i)
        if (AimCocktailStep(sc.steps[i]) || (sc.steps[i].kind == kStepMagic && sc.steps[i].id == 1263590u)) return true;
    return false;
}

inline void RunStep(const Kit& k, Slot& c, const Step& st, int index) noexcept {
    const UP owner = c.bulletOwner;
    if (!owner || owner != LocalPlayer()) return;
    if(k.rightBlade&&(!c.actor||!c.actionConfirmed||!relic_sys::Has(owner,8975207)))return;
    if (st.kind == kStepEffect) {
        relic_sys::Apply(owner, st.id, "clone_step", true);
        Log("%s_CLONE_STEP|i=%d|ms=%u|sp=%u", k.tag, index, unsigned(st.ms), st.id);
        return;
    }
    const UP from = c.actor ? c.actor : owner;
    SN::Position pos{}, rot{};
    const int via = SourcePose(from, st.dmy, pos, rot);
    if (via < 0) { Log("%s_CLONE_STEP|i=%d|ms=%u|bpc=%u|via=none", k.tag, index, unsigned(st.ms), st.id); return; }
    // Re-read the live lock at the muzzle, before the blade offset. Keep pitch,
    // projectile spread, origin and the full authored pose when the lock is lost.
    const bool locked = k.bulletSource == kSourceTechnique && !k.rightBlade &&
        AimCocktailStep(st) && FaceLockedEnemy(pos, rot.y, true);
    if (st.fwd != 0.0f) {
        // For the private sword clip the visual forward axis is -Z.
        const float yaw=k.rightBlade?k.swordTargetYaw:rot.y;
        pos.x += std::sin(yaw) * st.fwd;
        pos.z += std::cos(yaw) * st.fwd;
    }
    ShotInfo si{};
    const bool magic = st.kind == kStepMagic;
    // the fire lob has no homing. Aim from the clone's actual muzzle
    // at release, retaining its arc, origin, technique source and network owner.
    if (magic && st.id == 8000u && st.slot == 0) {
        static std::atomic<unsigned> lines{};
        if (lines.fetch_add(1, std::memory_order_relaxed) < 24)
            Log("%s_FIRE_AIM|locked=%u|yaw=%.3f", k.tag, unsigned(locked), double(rot.y));
    }
    // RunSteps has already consumed this step. The receiver owns exactly one emission.
    if (k.defer && k.defer(owner, c.castAtMs, st, pos, rot)) return;
    const bool ok = EmitAsPlayerEx(owner, st.id, magic ? int(st.slot) : -1, pos, rot, k.bulletSource, &si);
    if (ok) ++c.emitted;
    if (via) ++c.fellBack;
    Log("%s_CLONE_STEP|i=%d|ms=%u|%s=%u|slot=%d|dmy=%d|via=%s%s|ok=%u|src=%d|wep=%d|magic=%d|bullet=%d|stat=%.2f,%.2f,%.2f,%.2f|pos=%.2f,%.2f,%.2f|rot=%.2f,%.2f",
        k.tag, index, unsigned(st.ms), magic ? "mg" : "bpc", st.id, magic ? int(st.slot) : -1, st.dmy,
        via == 0 ? "dmy" : via == 1 ? "body" : "root", c.actor ? "" : "_owner",
        unsigned(ok), si.src, si.weapon, si.magic, si.bullet, double(si.stat[0]), double(si.stat[1]), double(si.stat[2]), double(si.stat[3]),
        double(pos.x), double(pos.y), double(pos.z), double(rot.x), double(rot.y));
}

// When the clone starts to fade: right after the last step (the last hit is out), never later than fadeAtMs.
inline std::uint32_t FadeAtMs(const Kit& k, const Script& sc) noexcept {
    std::uint32_t last = 0;
    for (int i = 0; i < sc.stepN && i < kMaxSteps; ++i) if (sc.steps[i].ms > last) last = sc.steps[i].ms;
    const std::uint32_t tail = last + k.fadeTailMs;
    return tail < sc.fadeAtMs ? tail : sc.fadeAtMs;
}

// Steps due by now. Time runs from the confirmed action start (else from the cast after 450 ms).
inline bool RunSteps(const Kit& k, Slot& c, std::uint64_t now) noexcept {
    const Script* sc = c.script;
    if (!sc) return true;
    if (!c.actAtMs) {
        if ((k.rightBlade&&c.actor)||now < c.castAtMs + 450u) return false;
        c.actAtMs = c.castAtMs;
    }
    const std::uint64_t t = now - c.actAtMs;
    bool all = true;
    for (int i = 0; i < sc->stepN && i < kMaxSteps; ++i) {
        if (c.stepsDone & (1u << i)) continue;
        if (t < sc->steps[i].ms) { all = false; continue; }
        c.stepsDone |= 1u << i;
        RunStep(k, c, sc->steps[i], i);
    }
    return all && t >= FadeAtMs(k, *sc);
}

inline void Tick(const Kit& k, Slot& c, UP world, UP srcPlayer, bool keepParked, U32 map, std::uint64_t now) noexcept {
    if (c.phase == Phase::Retiring) return;  // WatchClones retries before the ready gate
    if (c.phase == Phase::Orphan) {
        if (!c.bulletOwner || c.bulletOwner != LocalPlayer() || RunSteps(k, c, now)) {
            Log("%s_CLONE_ORPHAN_DONE|emitted=%u", k.tag, c.emitted);
            const std::uint64_t nextTry = c.nextSpawnTryMs;
            c = Slot{};
            c.nextSpawnTryMs = nextTry;
        }
        return;
    }
    if (!world || !srcPlayer) {
        if (c.actor) Destroy(k, c, world, "no_world_or_src");
        return;
    }
    if (!c.actor) {
        if (keepParked && now >= c.nextSpawnTryMs) {
            const SN::Position p = SN::CurrentPoint(srcPlayer);
            if (!SN::Finite(p)) return;
            // On the way in (bird, falling) the owner's height keeps changing: a clone spawned there falls and dies.
            if (!c.parkProbe || std::fabs(p.y - c.parkProbeY) > 0.3f) {
                c.parkProbe = true;
                c.parkProbeY = p.y;
                c.nextSpawnTryMs = now + 700u;
                return;
            }
            if (Spawn(k, c, world, srcPlayer, c.ownerSteam, true, false, map, p, SN::Yaw(srcPlayer), now)) return;
            c.parkProbe = false;
        }
        return;
    }
    if (c.world != world) { Destroy(k, c, world, "world_changed"); return; }
    const auto r = SN::ReadActor(world, c.actor);
    if (!r.valid || r.identity.handle != c.handle) {
        Log("%s_CLONE_LOST|chr=%p|phase=%u", k.tag, reinterpret_cast<void*>(c.actor), unsigned(c.phase));
        // The script must not stop with the clone: finish it from the owner.
        const bool resume = c.phase == Phase::Casting && c.bulletOwner && c.script;
        const Slot keep = c;
        if (!Destroy(k, c, world, "lost")) return;
        c.nextSpawnTryMs = now + 1500u;
        if (resume) {
            c.phase = Phase::Orphan;
            c.script = keep.script; c.bulletOwner = keep.bulletOwner; c.stepsDone = keep.stepsDone;
            c.castAtMs = keep.castAtMs; c.actAtMs = keep.actAtMs ? keep.actAtMs : keep.castAtMs;
        }
        return;
    }
    if (Dead(r)) {
        static std::atomic<unsigned> s_dead{};
        if (s_dead.fetch_add(1) < 12)
            Log("%s_CLONE_DEAD|chr=%p|phase=%u|pos=%.1f,%.1f,%.1f", k.tag, reinterpret_cast<void*>(c.actor), unsigned(c.phase),
                double(r.point.x), double(r.point.y), double(r.point.z));
        const bool resume = c.phase == Phase::Casting && c.bulletOwner && c.script;
        const Slot keep = c;
        c.nextSpawnTryMs = now + 1500u;
        if (!Destroy(k, c, world, "dead")) return;
        if (resume) {
            c.phase = Phase::Orphan;
            c.script = keep.script; c.bulletOwner = keep.bulletOwner; c.stepsDone = keep.stepsDone;
            c.castAtMs = keep.castAtMs; c.actAtMs = keep.actAtMs ? keep.actAtMs : keep.castAtMs;
        }
        return;
    }
    if (r.aiKnown && r.aiEnabled) (void)SN::Ai(r.identity, false);
    (void)NoCharacterHit(k, c.actor);

    if (c.phase == Phase::Casting) {
        if (!c.actionConfirmed && now >= c.retryAtMs && now - c.castAtMs <= (k.rightBlade?1100u:450u)) {
            c.retryAtMs = now + 50u;
            c.actionConfirmed = StartAction(k, c, r, srcPlayer);
            if (c.actionConfirmed) {
                c.actAtMs = now;
                Log("%s_CLONE_ACT_RETRY_OK|act=%u|ms=%llu", k.tag, c.actionId, now - c.castAtMs);
            }
        }
        if(k.rightBlade&&!c.actionConfirmed&&now>c.castAtMs+1100u){
            Log("BLIND_TIMEOUT|action=%u",c.actionId);
            Destroy(k,c,world,"blind_timeout");return;
        }
        // Only a warp that did not take: the action's own root motion is the point.
        if (!k.rightBlade && now - c.castAtMs <= 150u) {
            const float dx = r.point.x - c.castPos.x, dy = r.point.y - c.castPos.y, dz = r.point.z - c.castPos.z;
            if (dx * dx + dy * dy + dz * dz > 2.25f) (void)SN::WarpTo(r.identity, c.castPos, SN::Position{0.0f, c.castYaw, 0.0f, 0.0f});
        }
        if (RunSteps(k, c, now) || now >= c.castAtMs + 12000u) {
            __try { SN::ApplyHere(c.actor, k.recallMistSp); }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
            Log("%s_CLONE_FADE|act=%u|ms=%llu|emitted=%u|fellBack=%u", k.tag, c.actionId, now - c.castAtMs, c.emitted, c.fellBack);
            c.phase = Phase::Fading;
            c.phaseAtMs = now;
        }
        return;
    }
    if (c.phase == Phase::Fading) {
        if (now >= c.phaseAtMs + k.fadeHoldMs) {
            if (c.ephemeral || !keepParked) {
                Destroy(k, c, world, "fade_done");
            } else {
                __try { if (!SN::HasEffect(c.actor, k.hideSp)) SN::ApplyHere(c.actor, k.hideSp); }
                __except (EXCEPTION_EXECUTE_HANDLER) {}
                DressEffects(c.actor,false);
                c.phase = Phase::Parked;
                c.phaseAtMs = now;
                c.script = nullptr;
                c.bulletOwner = 0;
            }
        }
        return;
    }
    if (c.phase == Phase::Parked) {
        if (!keepParked) { Destroy(k, c, world, "park_disabled"); return; }
        __try {
            if (!SN::HasEffect(c.actor, k.hideSp)) SN::ApplyHere(c.actor, k.hideSp);
            if (!SN::HasEffect(c.actor, k.protectSp)) SN::ApplyHere(c.actor, k.protectSp);
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
        DressEffects(c.actor,false);
        if (now >= c.lastSyncMs + 250u) {
            c.lastSyncMs = now;
            (void)SyncLook(c, srcPlayer, false,k.rightBlade);
            const SN::Position mp = SN::CurrentPoint(srcPlayer);
            if (SN::Finite(mp)) {
                const float dx = r.point.x - mp.x, dy = r.point.y - mp.y, dz = r.point.z - mp.z;
                if (dx * dx + dy * dy + dz * dz > 3025.0f) {   // > 55 m: follow while hidden so the engine keeps it active
                    (void)SN::WarpTo(r.identity, mp, SN::Position{0.0f, SN::Yaw(srcPlayer), 0.0f, 0.0f});
                }
            }
        }
    }
}
}  // namespace player_clone
