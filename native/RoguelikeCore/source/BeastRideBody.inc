// 坐着打 + 坐到背上: the natives behind them. Included by BeastRide.inc inside namespace beast_ride.
//   Pose     the animation task's EndFrame (vtable slot, once per frame, all characters done) hands over every rider's local pose; the
//            rider's is rewritten there (BeastRideSit.h) before the pose DLL behind us retargets it to a skin
//   Script   0x3f7b40 is the only way into the env() switch: a rider never falls, jumps, rolls, walks or flinches, and the press that
//            ended the seat clip is answered once more, so it is not lost
//   Shots    the direction of a shot of the local rider (0x3db7f0, asked by 0x3dbd50): straight at the target (BeastRide.h ShotAt)
//   Prompt   the HUD builder reads one text id from the prompt manager; ours is lent to it for the length of the call, and only
//            when the game has nothing of its own to show
namespace king { inline void Lay(bool after) noexcept; inline float SizeOf(UP beast) noexcept; }   // 王狼合体: the merged beasts, BeastKing.inc
namespace toss { inline void Lay(bool after) noexcept; inline bool Holds(UP chr) noexcept; }   // 深渊投技: the teammate on the sword, AllyToss.inc
namespace body {
inline constexpr UP kEndSlotRva = 0x2c9af38, kEndRva = 0x1b45610, kBehaviorVtable = 0x2c0fef0, kHkbVtable = 0x2e1a2b8;
inline constexpr UP kEnvEntryRva = 0x3f7b40, kEnvRva = 0x3f7b50, kArgRva = 0xd405e0, kRequestRva = 0x3e91a0, kHudCallRva = 0x7c91a3, kHudRva = 0x7c67e0, kPromptRva = 0x3c177d8;
inline constexpr U8 kEnvEntry[] = {0xe9,0x0b,0x00,0x00,0x00}, kHudCall[] = {0xe8,0x38,0xd6,0xff,0xff};
inline constexpr NativeGuard kEndGuards[] = {{kEndRva, 13, {0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9}}};
inline constexpr NativeGuard kEnvGuards[] = {
    {kEnvRva, 24, {0x48,0x8b,0xc4,0x48,0x89,0x58,0x10,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8d,0x68,0xa1,0x48,0x81}},
    {kArgRva, 24, {0xe9,0x44,0x9d,0xc5,0xff,0x4c,0x8b,0xe2,0x48,0x8b,0xf9,0x4c,0x8b,0x41,0x10,0x4c,0x2b,0x41,0x08,0x48,0xb8,0xab,0xaa,0xaa}},
    {kRequestRva, 24, {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x30,0x41,0x8b,0xf8,0x8b,0xf2,0x48,0x8b,0xd9,0xe8}},
};
inline constexpr NativeGuard kHudGuards[] = {
    {kHudRva, 24, {0x48,0x8b,0xc4,0x48,0x89,0x58,0x10,0x48,0x89,0x70,0x18,0x48,0x89,0x78,0x20,0x55,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57}},
    {0x7c69cc, 4, {0x44,0x8b,0x79,0x34}},
};

// ---- who rides: read by the script threads on every env() call
inline constexpr int kRiders = 12;
// Only actors for which NoGrab actually ran. Mark is shared with carry, which must stay grabbable.
inline std::atomic<UP> defended[kRiders]{};
inline std::atomic<UP> riders[kRiders]{}; inline std::atomic<int> riding{}; inline std::atomic<UP> player{}; inline std::atomic<U32> again{};
inline std::atomic<bool> seated[kRiders]{};   // on a seat: Mark is shared with 叼起 and 深渊投掷, whose ally hangs in the air
inline std::atomic<bool> envOn{}, hudOn{}, poseOn{};
inline std::atomic<U32> answered{};
inline void Mark(UP chr, bool on, bool seat = false) noexcept {
    int n{}, free = -1; bool in{};
    for (int i = 0; i < kRiders; ++i) {
        UP x = riders[i].load(); if (x == chr) { if (on) { in = true; seated[i] = seat; } else { defended[i] = 0; seated[i] = false; riders[i] = 0; x = 0; } }
        if (x) ++n; else if (free < 0) free = i;
    }
    if (on && !in && free >= 0) { defended[free] = 0; seated[free] = seat; riders[free] = chr; ++n; }
    riding = n;
}
// A fall is counted from the last ground the character stood on (physics +0x160, env 224; 0x468e61 copies +0x70 there while it stands). Placing it (0x468060) leaves that alone, so on the back
// it stayed where the rider got on: 60 m further down any move of the air was a fall death, and over 20 m the way off was a deadly landing. It goes along, as in the game's own transfers (0x467af0).
inline constexpr NativeGuard kLevelGuards[] = {
    {0x4420aa, 18, {0x48,0x8b,0x88,0xb8,0x01,0x00,0x00,0x48,0x8b,0x49,0x68,0x0f,0x10,0xb1,0x60,0x01,0x00,0x00}},
    {0x468e61, 11, {0x0f,0x10,0x47,0x70,0x0f,0x11,0x87,0x60,0x01,0x00,0x00}},
};
inline std::atomic<bool> levelOn{};
inline bool Level(UP chr) noexcept {
    if (!levelOn.load(std::memory_order_relaxed)) return false;
    __try {
        const UP mods = Read<UP>(chr + 0x1b8), phys = mods ? Read<UP>(mods + 0x68) : 0; if (!phys) return false;
        const SN::Position at = Read<SN::Position>(phys + 0x70); if (!SN::Finite(at)) return false;
        *reinterpret_cast<SN::Position*>(phys + 0x160) = at; return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// Keep the carried ally available for recovery and targeting on all peers.
//   NoPush   it and the beast do not push each other and every blow still lands. HitOff's bit 0 of ctrl+0xF8 puts the hit bodies on layer 1 as well, which nothing touches (0x3a0970;
//           seen in the game: ECHO_LAYER flags=41 layer=01), so no hit, no Immortal March and no hook reached it. Bit 23, the game's own for its companions (0x317ad6), is read by 0x3a05e0 alone
//   NoLock  the game's own "not this frame" for its lock-on, only on the machine of the beast's own player
//   Blow .. the beast's own blows go past what it holds, as they always have: 0x52d0cf a character's hit on a character, 0x52d039 a bullet's (+0xB0 its owner's handle)
//   Hooked  who has the grapple in it: [modules+0x138], +0x70 there, +0x71 it holds, +0x78 what it holds; the game tells every machine (0x448000)
//           c9997.hks stops and idles by itself. The way it turns to goes past this (ctrl+0x358 moves, +0x359 turns: 0x3ab810), so turning goes on as ever. On every machine
struct Bite { std::atomic<UP> ally{}, beast{}; std::atomic<std::uint64_t> id{}; }; inline Bite bites[kRiders]{};
inline std::atomic<bool> noPushOn{}, ownOn{}, lockOn{}, voiceOn{}, humOn{}, hookOn{}, paceOn{}; inline std::atomic<U32> passed{};
inline constexpr UP kNoPushRva = 0x39ce70, kNoLockRva = 0x4b13d0, kLockPoints = 0x338, kBlowCallRva = 0x52d0cf, kBlowRva = 0x43ed80, kShotHitCallRva = 0x52d039, kShotHitRva = 0x33c120, kBulletLord = 0xB0, kRopeVtable = 0x2c123e8, kRopeEndRva = 0xaec6d0;
inline constexpr U32 kNoPushBit = 1u << 23;
inline constexpr U8 kBlowCall[] = {0xe8,0xac,0x1c,0xf1,0xff}, kShotHitCall[] = {0xe8,0xe2,0xf0,0xe0,0xff};
inline constexpr NativeGuard kNoPushGuards[] = {{kNoPushRva, 33, {0x44,0x8b,0x81,0xf8,0x00,0x00,0x00,0x41,0x8b,0xc0,0x0f,0xba,0xf0,0x17,0x41,0x0f,0xba,0xe8,0x17,0x84,0xd2,0x44,0x0f,0x44,0xc0,0x44,0x89,0x81,0xf8,0x00,0x00,0x00,0xc3}}};
inline constexpr NativeGuard kLockGuards[] = {{kNoLockRva, 31, {0x48,0x83,0xec,0x28,0x45,0x33,0xc0,0x41,0x8d,0x50,0x0d,0xe8,0x90,0x10,0x34,0x02,0x48,0x85,0xc0,0x74,0x05,0x66,0x83,0x48,0x28,0x01,0x48,0x83,0xc4,0x28,0xc3}}};
inline U32 NoPushBit() noexcept { return noPushOn.load(std::memory_order_relaxed) ? kNoPushBit : 1u; }   // the flag of ctrl+0xF8 it sets
inline bool NoPush(UP chr, bool on) noexcept {
    if (!noPushOn.load(std::memory_order_relaxed)) return HitOff(chr, on);
    const UP ctrl = Read<UP>(chr + 0x60);
    if (Read<UP>(chr) != imageBase + SN::PlayerVtable || !ctrl || Read<UP>(ctrl) != imageBase + PC::kPlayerCtrlVtable || Read<UP>(ctrl + 0x10) != chr || !Read<UP>(ctrl + 0x28)) return false;
    if (((Read<U32>(ctrl + 0xF8) & kNoPushBit) != 0) != on) Fn<void(__fastcall*)(UP, U8)>(kNoPushRva)(ctrl, U8(on ? 1 : 0));   // the game notices the change by itself, 0x39d540
    return true;
}
inline constexpr NativeGuard kRopeGuards[] = {{kRopeEndRva, 24, {0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xfa,0x48,0x8b,0xf1,0x48,0x8b,0x11,0x48,0x8b,0xc2,0x48,0x89}}};
inline U32 Layer(UP chr) noexcept { const UP ctrl = Read<UP>(chr + 0x60), body_ = ctrl ? Read<UP>(ctrl + 0x28) : 0; return body_ ? Read<U32>(body_ + 0xEC) & 0xff : 0; }   // of its hit bodies: 0x23 = can be hit, 1 = nothing touches it
inline void Grip(UP ally, UP beast, std::uint64_t id, bool on) noexcept {
    int free = -1; bool in{}; for (int i = 0; i < kRiders; ++i) { const UP x = bites[i].ally.load(); if (x == ally) { if (on && bites[i].beast.load() == beast) in = true; else bites[i].ally = 0, free = i; } else if (!x && free < 0) free = i; }
    if (on && !in && free >= 0) { bites[free].beast = beast; bites[free].id = id; bites[free].ally = ally; }
}
inline const Bite* Bitten(UP victim) noexcept { for (const auto& b : bites) if (victim && b.ally.load(std::memory_order_acquire) == victim) return &b; return nullptr; }
inline bool Same(std::uint64_t a, std::uint64_t b) noexcept { return ((a ^ b) & 0xffffffffffull) == 0; }
inline void Keep(UP ally, UP beast, std::uint64_t id, bool in, bool mine) noexcept {                    // every frame it is held; mine: this machine's own beast
    Grip(ally, beast, id, in);
    if (in && mine && lockOn.load(std::memory_order_relaxed)) __try { Fn<void(__fastcall*)(UP)>(kNoLockRva)(ally + kLockPoints); } __except (EXCEPTION_EXECUTE_HANDLER) { lockOn = false; Log("BEAST_MOUTH_LOCK_FAULT"); }
}
inline UP __fastcall Blow(UP pair, UP victim, UP striker) { if (const Bite* b = Bitten(victim); b && striker == b->beast.load(std::memory_order_relaxed)) { ++passed; return 0; } return Fn<UP(__fastcall*)(UP, UP, UP)>(kBlowRva)(pair, victim, striker); }
inline UP __fastcall ShotHit(UP pair, UP victim, UP bullet) {
    const auto owner = bullet ? Read<std::uint64_t>(bullet + kBulletLord) : 0;
    if (const Bite* b = Bitten(victim); b && Same(owner, b->id.load(std::memory_order_relaxed))) { ++passed; return 0; }
    // 0x3510A0 -> 0x33CA49 copies the shooter's handle at every split.
    // Bind only this native hit, not another spell landing near it.
    const auto saved = recluse_tree::tl_shot;
    recluse_tree::tl_shot = {pair, victim, owner};
    __try { return Fn<UP(__fastcall*)(UP, UP, UP)>(kShotHitRva)(pair, victim, bullet); }
    __finally { recluse_tree::tl_shot = saved; }
}
inline UP Hooked(UP world, UP me, UP ally) noexcept {
    if (!hookOn.load(std::memory_order_relaxed)) return 0;
    __try {
        UP all[7]{me}; const U32 n = 1 + SN::Teammates(world, all + 1, 6);
        for (U32 i = 0; i < n; ++i) {
            const UP chr = all[i], mods = chr && chr != ally ? Read<UP>(chr + 0x1b8) : 0, rope = mods ? Read<UP>(mods + 0x138) : 0;
            if (!rope || Read<UP>(rope) != imageBase + kRopeVtable || !Read<U8>(rope + 0x70) || !Read<U8>(rope + 0x71)) continue;
            std::uint64_t end = ~std::uint64_t{}; Fn<void(__fastcall*)(UP, std::uint64_t*)>(kRopeEndRva)(rope + 0x78, &end); if (SN::Resolve(world, end) == ally) return chr;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { hookOn = false; Log("BEAST_MOUTH_HOOK_FAULT"); }
    return 0;
}
inline constexpr UP kPaceCallRva = 0x407680, kPaceRva = 0x39bce0, kPace = 0x3b0; inline constexpr U8 kPaceCall[] = {0xe8,0x5b,0x46,0xf9,0xff}; inline constexpr Ms RootMs = 250;   // RootMs: nobody says so any more = it walks again
inline constexpr NativeGuard kPaceGuards[] = {{kPaceRva, 9, {0xf3,0x0f,0x10,0x81,0xb0,0x03,0x00,0x00,0xc3}}};
struct Root { std::atomic<UP> beast{}; std::atomic<Ms> until{}; }; inline Root roots[kRiders]{};
inline void Plant(UP beast, bool on, Ms now) noexcept {                                             // every frame it is to stand
    Root* free{}; for (Root& r : roots) { const UP x = r.beast.load(); if (x == beast) { if (on) r.until = now + RootMs; else r.beast = 0; return; } if (!free && (!x || now >= r.until.load())) free = &r; }
    if (on && free) { free->until = now + RootMs; free->beast = beast; }
}
inline bool Planted(UP chr, Ms now) noexcept { for (const Root& r : roots) if (chr && r.beast.load(std::memory_order_relaxed) == chr) return now < r.until.load(std::memory_order_relaxed); return false; }
inline float __fastcall Pace(UP ctrl) { const float v = *reinterpret_cast<const float*>(ctrl + kPace); return v > 0 && Planted(*reinterpret_cast<const UP*>(ctrl + 0x10), Clock()) ? 0.f : v; }
// Every frame. The game moves a character every 1, 2, 5 or 30 frames, by how near it is and how many others there are (chr+0xB4: 0x521460 deals them out, 0x5229c0 goes by
// it). In a crowd a teammate's beast and that teammate got 2 each, and not the same frames: the beast's own frame moved it on, its player's frame put it back to where that
// +0xB8 is the game's own ceiling for the interval (0x3d7490 sets it, 0x3d7540 keeps to it, -2 = none): 0 for a beast with riders, its player, the riders and the
// weapons' bearers, and given back when nobody has asked for RateMs
inline constexpr UP kRateRva = 0x3d7540, kRateFreeRva = 0x3c9c00, kRate = 0xB4, kRateTop = 0xB8; inline constexpr U32 kRateNone = 0xfffffffeu; inline constexpr Ms RateMs = 300; inline constexpr int kSteady = 32;
inline constexpr NativeGuard kRateGuards[] = {
    {kRateRva, 36, {0xf6,0x81,0xf2,0x01,0x00,0x00,0x01,0x75,0x40,0x44,0x8b,0x81,0xbc,0x00,0x00,0x00,0x8b,0x81,0xb8,0x00,0x00,0x00,0x45,0x85,0xc0,0x78,0x0b,0x85,0xc0,0x78,0x19,0x41,0x3b,0xc0,0x41,0x0f}},
    {kRateFreeRva, 11, {0xc7,0x81,0xb8,0x00,0x00,0x00,0xfe,0xff,0xff,0xff,0xc3}},
};
struct Steady { UP chr{}; std::uint64_t handle{}; U32 was{}; Ms until{}; }; inline Steady steadies[kSteady]{}; inline int rateOk = -1;
inline void EveryFrame(UP chr, Ms now) noexcept {                                         // frame thread
    if (rateOk < 0) { const UP bad = FirstBad(kRateGuards); rateOk = bad ? 0 : 1; Log("BEAST_RATE_READY|ok=%d|guard=%llx", rateOk, static_cast<unsigned long long>(bad)); } if (!rateOk || !chr) return;
    __try {
        const auto id = Read<std::uint64_t>(chr + 8); Steady* free{};
        for (auto& x : steadies) { if (x.chr == chr && x.handle == id) { x.until = now + RateMs; if (const U32 v = Read<U32>(chr + kRateTop, kRateNone)) { x.was = v; (void)SN::SetValue(chr + kRateTop, 0u); } return; } if (!x.chr && !free) free = &x; }
        if (!free) return; const U32 was = Read<U32>(chr + kRateTop, kRateNone), rate = Read<U32>(chr + kRate); if (!SN::SetValue(chr + kRateTop, 0u)) return; *free = {chr, id, was, now + RateMs};
        static U32 said{}; if (++said <= 80) Log("BEAST_RATE|chr=%p|on=1|every=%d|top=%d", reinterpret_cast<void*>(chr), int(rate), int(was));
    } __except (EXCEPTION_EXECUTE_HANDLER) { rateOk = 0; Log("BEAST_RATE_FAULT"); }
}
inline void Unsteady(UP world, Ms now) noexcept {                                          // once a frame: those nobody asks for any more
    for (auto& x : steadies) if (x.chr && now >= x.until) { __try { if (world && SN::Resolve(world, x.handle) == x.chr && Read<U32>(x.chr + kRateTop, 1u) == 0) (void)SN::SetValue(x.chr + kRateTop, x.was); } __except (EXCEPTION_EXECUTE_HANDLER) {} x = Steady{}; }
}
// The bearers of the merged beast's weapons hang in the air. The script lets whoever falls for 12 s fall to its death (c0000.hks, IsHamariFallDeath): each of them died
// 14.3 s after it came, and after the third one that head had no weapon and no trail any more ( four logs). They hear that they do not fall, like the riders.
inline std::atomic<UP> floats[8]{}; inline std::atomic<int> floating{};
inline void Float(UP chr, bool on) noexcept {
    int free = -1, n = 0; bool in{}; for (int i = 0; i < 8; ++i) { UP x = floats[i].load(); if (chr && x == chr) { if (on) in = true; else { floats[i] = 0; x = 0; } } if (x) ++n; else if (free < 0) free = i; }
    if (chr && on && !in && free >= 0) { floats[free] = chr; ++n; } floating = n;
}
inline bool Floats(UP chr) noexcept { for (const auto& x : floats) if (chr && x.load(std::memory_order_relaxed) == chr) return true; return false; }
//   NoGrab  nobody can take hold of it: [[chr+0x60]+0xC8]+0x21 = 0xff, the script's own SetThrowDefInvalid (act 103), which every grab asks about first (0x3d3ea0). The character's update
//           clears it at its end (0x397f1a), so it is written after every frame, on every machine. What the rider does to others is +0x20 and stays
//   Dodges  the hits the script answers with a move of its own, not with a flinch: Wylder's Sixth Sense and the Undertaker's trance (bits 11 and 13 of the action flags +0x30, env 391 and 421),
//           the two counter stances, and the horn at 1 HP. For every other hit the script is told that this character does not flinch (env 349, ExecDamage in c0000.hks)
inline std::atomic<bool> grabOn{}; inline std::atomic<U32> steady{};
inline constexpr UP kThrowNode = 0xC8, kThrowDefence = 0x21; inline constexpr U32 kOwnMove = 1u << 11 | 1u << 13, kCounter[] = {718050, 708050}, kHorn = 99320;
inline constexpr NativeGuard kGrabGuards[] = {
    {0x397fc0, 8, {0x80,0x79,0x19,0xff,0x0f,0x95,0xc0,0xc3}},
    {0x3d3f48, 20, {0x48,0x8b,0x4b,0x60,0x48,0x8b,0x89,0xc8,0x00,0x00,0x00,0x48,0x83,0xc1,0x08,0xe8,0x64,0x40,0xfc,0xff}},
    {0x397f1a, 5, {0x66,0x44,0x89,0x41,0x18}},
};
inline constexpr UP kGrabCallRva = 0x3d3f57;
inline constexpr U8 kGrabCall[] = {0xe8,0x64,0x40,0xfc,0xff};
// Victim test only. 397f1a can have already cleared the one-frame byte.
inline bool __fastcall CanBeGrabbed(UP context) noexcept {
    if (context && riding.load(std::memory_order_acquire)) {
        for (int i = 0; i < kRiders; ++i)
            if (defended[i].load(std::memory_order_acquire) == context && riders[i].load(std::memory_order_acquire)) return false;
    }
    return Fn<bool(__fastcall*)(UP)>(0x397fc0)(context);
}
inline bool NoGrab(UP chr) noexcept {
    const UP ctrl = grabOn.load(std::memory_order_relaxed) ? Read<UP>(chr + 0x60) : 0, node = ctrl && Read<UP>(ctrl + 0x10) == chr ? Read<UP>(ctrl + kThrowNode) : 0;
    if (!node || Read<UP>(node) != ctrl) return false;
    for (int i = 0; i < kRiders; ++i) if (riders[i] == chr) { defended[i] = node + 8; break; }
    *reinterpret_cast<U8*>(node + kThrowDefence) = 0xff; return true;
}
inline bool Dodges(UP chr) noexcept {
    const UP mods = Read<UP>(chr + 0x1b8), flags = mods ? Read<UP>(mods + 8) : 0, data = mods ? Read<UP>(mods) : 0;
    if (flags && (Read<U32>(flags + 0x30) & kOwnMove)) return true;
    for (const U32 x : kCounter) if (SN::HasEffect(chr, x)) return true;
    return data && Read<U32>(data + 0x140) <= 1 && SN::HasEffect(chr, kHorn);
}
enum Arm : int { ArmJump = 6, ArmCrouch = 13, ArmBackstep = 18, ArmRoll = 19, ArmStep = 27 };
// What the script hears instead of the game's answer; -1 = the game's own. `arg` reads the call's argument, only when it matters.
// seat: it stands on the ground. Told only that it does not fall, it still took every move of the air (no ground: 201, 248), and those wait for a landing that never comes on the back:
// 追踪者's 连翻重斩 hung there and after 12 s the script let him fall to his death (315 IsHamariFallDeath)
template <class A> inline int Answer(int id, bool replayHere, U32 mask, A&& arg, bool dodges = false, bool seat = false) noexcept {
    switch (id) {
    case 201: case 248: return seat ? 1 : -1;                                          // IsLanding, IsTruelyLanding
    case 224: case 315: return seat ? 0 : -1;                                          // GetFallHeight, IsHamariFallDeath
    case 200: return 0;                                                               // IsFalling: held on the back, not in the air
    case 349: return dodges ? -1 : 1;                                                  // IsDamageMotionOff: a hit costs health, never a flinch or a fall
    case 1109: return replayHere && mask ? 1 : -1;                                       // HasActionRequest
    case 1116: return arg() == 100200 ? 1 : -1;                                          // GetSpEffectID 100200: does not set off walking
    case 1106: {                                                                      // ActionRequest
        const int a = arg(); if (a == ArmJump || a == ArmCrouch || a == ArmBackstep || a == ArmRoll || a == ArmStep) return 0;
        return replayHere && a >= 0 && a < 32 && (mask >> a & 1) ? 1 : -1;
    }
    default: return -1;
    }
}
inline int Asked(const UP* ctx, int id, UP lua) noexcept {
    __try {
        const UP chr = ctx[0]; bool rider{}, seat{}; for (int i = 0; i < kRiders; ++i) if (chr && riders[i].load(std::memory_order_relaxed) == chr) { rider = true; seat |= seated[i].load(std::memory_order_relaxed); }
        if (!rider) return -1;
        const U32 mask = again.load(std::memory_order_relaxed); const bool mine = chr == player.load(std::memory_order_relaxed);
        const int a = Answer(id, mine, mask, [&] { return Fn<int(__fastcall*)(UP, int, int)>(kArgRva)(lua, 2, -1); }, id == 349 && Dodges(chr), seat);
        if (a == 1 && id == 349) steady.fetch_add(1, std::memory_order_relaxed);
        if (a == 1 && id == 1106) answered.fetch_add(1, std::memory_order_relaxed);
        return a;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// 蓄力发射: with an ally in the mouth the roar key (ACTION_ARM_L1) of this machine's beast is ours. The script hears nothing of it; a short press is passed on once it is known to be one.
inline constexpr int ArmRoar = 2; inline std::atomic<UP> hound{}; inline std::atomic<Ms> growl{};   // the beast whose key it is; until when the press is passed on
inline std::atomic<bool> still{};   // it charges: none of the other keys either, every one of them takes it from the spot
inline int Heard(bool ours, int arm, bool pass, bool stay = false) noexcept { return !ours ? -1 : arm == ArmRoar ? pass ? 1 : 0 : stay ? 0 : -1; }
inline int Kept(const UP* ctx, UP lua) noexcept {
    __try { return ctx[0] == hound.load(std::memory_order_relaxed) ? Heard(true, Fn<int(__fastcall*)(UP, int, int)>(kArgRva)(lua, 2, -1), Clock() < growl.load(std::memory_order_relaxed), still.load(std::memory_order_relaxed)) : -1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// 王狼合体: keys that are ours for now, [0] this player on the seat, [1] this player's beast. The script hears that they are up.
inline std::atomic<UP> muted[2]{}; inline std::atomic<U32> mutes[2]{};
template <class A> inline int Hushed(int id, U32 mask, A&& arg) noexcept {
    if (id == 1109) return mask == 0xffffffffu ? 0 : -1; if (mask == 0xffffffffu) return 0; const int a = arg(); return a >= 0 && a < 32 && (mask >> a & 1) ? 0 : -1;
}
inline int Hush(const UP* ctx, int id, UP lua) noexcept {
    __try { for (int i = 0; i < 2; ++i) if (ctx[0] && ctx[0] == muted[i].load(std::memory_order_relaxed)) if (const U32 mask = mutes[i].load(std::memory_order_relaxed)) return Hushed(id, mask, [&] { return Fn<int(__fastcall*)(UP, int, int)>(kArgRva)(lua, 2, -1); }); return -1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
// c9997 ExecUltEnd checks the owner (386), but IsDead / ExecLand_TDB also
// treat the separate actor's immortality floor (1000 == 1) as a lethal hit.
// Use the owner to disambiguate only that floor. Never set either health pool.
// CSChrMajyuuModule stores ChrIns+0x78 EntityIds. Only ChrIns+8 uses SN::Resolve.
inline UP BeastLink(UP world, UP src) noexcept {
    Id key = Read<Id>(src, ~Id{});
    if (!world || world != SN::World() || U32(key >> 32) == 0xffffffffu) return 0;
    if (!ExactGuard(recluse_tree::kHitChrRva, recluse_tree::kHitChrBytes.data(),
                    recluse_tree::kHitChrBytes.size())) return 0;
    const Id wanted = key;
    const UP chr = Fn<recluse_tree::HitChrFn>(recluse_tree::kHitChrRva)(world, &key);
    return chr && Read<Id>(chr + 0x78, ~Id{}) == wanted ? chr : 0;
}
inline bool LivingOwner(UP* ctx) noexcept {
    __try {
        const UP dog = ctx ? *ctx : 0;
        if (!dog || Read<UP>(dog) != imageBase + SN::EnemyVtable || Read<U32>(dog + 0x68) != 100000u) return false;
        const UP module = Module(dog), world = SN::World();
        if (!module || !world) return false;
        const UP owner = BeastLink(world, module + 0x18);
        if (!owner || Read<UP>(owner) != imageBase + SN::PlayerVtable || !Changed(owner) || Read<U8>(owner + 0x710)) return false;
        const UP link = Module(owner);
        if (!link || BeastLink(world, link + 0x10) != dog) return false;
        const UP mods = Read<UP>(owner + 0x1b8), battle = mods ? Read<UP>(mods) : 0;
        return battle && Read<UP>(battle + 8) == owner && Read<U32>(battle + 0x140) > 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline UP __fastcall Env(UP* ctx, int id, UP lua) {
    if ((id == 1106 || id == 1109) && (muted[0].load(std::memory_order_relaxed) || muted[1].load(std::memory_order_relaxed))) if (const int a = Hush(ctx, id, lua); a >= 0) return UP(a);
    if (id == 1106 && hound.load(std::memory_order_relaxed)) if (const int a = Kept(ctx, lua); a >= 0) return UP(a);
    if (id == 200 && floating.load(std::memory_order_relaxed) && Floats(ctx[0])) return 0;
    if (riding.load(std::memory_order_relaxed) && (id == 200 || id == 201 || id == 224 || id == 248 || id == 315 || id == 349 || id == 1106 || id == 1109 || id == 1116)) if (const int a = Asked(ctx, id, lua); a >= 0) return UP(a);
    const UP result = Fn<UP(__fastcall*)(UP*, int, UP)>(kEnvRva)(ctx, id, lua);
    // The smallest live answer. Zero, real deaths, falls, and the owner's own check stay native.
    return id == 1000 && result == 1 && LivingOwner(ctx) ? UP(2) : result;
}
// The requests the game holds for this character right now, one bit per ACTION_ARM.
inline U32 Requests(UP chr) noexcept {
    const UP mods = Read<UP>(chr + 0x1b8), req = mods ? Read<UP>(mods + 0x80) : 0; U32 m{}; if (!req || !envOn) return 0;
    for (const int a : {0, 1, 2, 3, 7, 8, 9, 10, 16, 17, 21, 22, 26}) if (Fn<bool(__fastcall*)(UP, int, int)>(kRequestRva)(req, 1, a)) m |= 1u << a;
    return m;
}

// ---- the prompt
inline constexpr int kPromptText = 98988650, kPickText = 98988651, kPutText = 98988652;   // 坐到背上, 叼起, 放下;   // CL_MenuText_dlc01, not ActionButtonText: HudMainHook (WeaponSell.h) asks PromptLine first
inline std::atomic<int> offer{}; inline std::atomic<Ms> drawn{};   // offer: the text to show, 0 none
inline UP Lend(int text) noexcept {
    __try {
        const UP p = Read<UP>(imageBase + kPromptRva); if (!p || Read<int>(p + 0x34) > 0 || !Read<U8>(p + 0x28)) return 0;
        *reinterpret_cast<int*>(p + 0x34) = text; return p;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
inline void Back(UP p, int was, int text) noexcept { __try { if (Read<int>(p + 0x34) == text) *reinterpret_cast<int*>(p + 0x34) = was; } __except (EXCEPTION_EXECUTE_HANDLER) {} }
inline void __fastcall Draw(UP hud, float dt) {
    const int text = offer.load(std::memory_order_relaxed); int was = -1; if (const UP p = text ? Read<UP>(imageBase + kPromptRva) : 0) was = Read<int>(p + 0x34, -1);
    const UP lent = text ? Lend(text) : 0;
    Fn<void(__fastcall*)(UP, float)>(kHudRva)(hud, dt);
    if (lent) { Back(lent, was, text); drawn = Clock(); }
}

// ---- shots. TAE bullets and spells take their direction here on the shooter's machine and are sent as they left. Toward a lock or the
// enemy the game picked itself, the native answer only goes up or down, inside the move's own limits (TAE 238: 0 degrees sideways, 25..60 down,
// nothing below 5..20); without either it is level. The precise aim of a bow has its own path (0x3dc060) and does not come here.
inline constexpr UP kShotCallRva = 0x3dbdac, kShotRva = 0x3db7f0, kMayAimRva = 0x3e8010, kSoftRva = 0x3f4920;
inline constexpr U8 kShotCall[] = {0xe8,0x3f,0xfa,0xff,0xff};
inline constexpr NativeGuard kShotGuards[] = {
    {kShotRva, 24, {0x48,0x89,0x5c,0x24,0x20,0x55,0x56,0x57,0x48,0x8d,0xac,0x24,0x70,0xff,0xff,0xff,0x48,0x81,0xec,0x90,0x01,0x00,0x00,0x0f}},
    {0x3dbd98, 20, {0x41,0x0f,0x10,0x40,0x30,0x48,0x8d,0x54,0x24,0x30,0x4c,0x8d,0x44,0x24,0x20,0x0f,0x29,0x44,0x24,0x20}},
    {kMayAimRva, 31, {0x48,0xb8,0x00,0x00,0x00,0x00,0x00,0x40,0x00,0x00,0x48,0x85,0x41,0x58,0x75,0x0c,0xf6,0x81,0x60,0x02,0x00,0x00,0x40,0x75,0x03,0x32,0xc0,0xc3,0xb0,0x01,0xc3}},
    {kSoftRva, 24, {0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x83,0x79,0x38,0x00,0x48,0x8b,0xfa,0x48,0x8b,0xd9,0x74,0x29,0xe8}},
};
struct Shots { std::atomic<bool> on{}, level{}; std::atomic<float> feet{}, off{}; std::atomic<U32> all{}, locked{}, soft{}, flat{}; };
inline Shots shots{}; inline std::atomic<bool> shotOn{};
inline bool Locked(UP chr) noexcept { return Read<U8>(chr + 0xD1) == 1; }
// The enemy the game picked for a player without a lock.
inline bool Soft(UP chr, SN::Position& p) noexcept {
    const UP mods = shotOn ? Read<UP>(chr + 0x1b8) : 0, m = mods ? Read<UP>(mods + 0x100) : 0; alignas(16) SN::Position q{};
    if (!m || !Fn<bool(__fastcall*)(UP, SN::Position*)>(kSoftRva)(m, &q) || !SN::Finite(q)) return false;
    p = q; return true;
}
inline void Redirect(UP chr, SN::Position* out, const SN::Position* from) noexcept {
    __try {
        const UP mods = Read<UP>(chr + 0x1b8), flags = mods ? Read<UP>(mods + 8) : 0;
        if (!flags || !Fn<bool(__fastcall*)(UP)>(kMayAimRva)(flags)) return;             // a move that never aims (a circle around the caster)
        const Dir was{out->x, out->y, out->z}; Dir now{}; SN::Position goal{}; const bool locked = Locked(chr); bool ok{};
        ++shots.all;
        if (locked) goal = Read<SN::Position>(chr + 0xE0);
        if (locked ? SN::Finite(goal) : Soft(chr, goal)) { ok = ShotAt({goal.x - from->x, goal.y - from->y, goal.z - from->z}, was.x, was.z, now); if (ok) ++(locked ? shots.locked : shots.soft); }
        else if (shots.level) { ok = ShotLevel(was, from->y - shots.feet, now); if (ok) ++shots.flat; }
        if (!ok) return;
        const float turn = std::acos(std::clamp(was.x * now.x + was.y * now.y + was.z * now.z, -1.f, 1.f)); if (turn > shots.off) shots.off = turn;
        out->x = now.x; out->y = now.y; out->z = now.z;
    } __except (EXCEPTION_EXECUTE_HANDLER) { shots.on = false; }
}
inline SN::Position* __fastcall Shot(UP chr, SN::Position* out, const SN::Position* from) {
    SN::Position* r = Fn<SN::Position*(__fastcall*)(UP, SN::Position*, const SN::Position*)>(kShotRva)(chr, out, from);
    if (shots.on.load(std::memory_order_relaxed) && chr == player.load(std::memory_order_relaxed)) Redirect(chr, out, from);
    return r;
}

// ---- the pose
struct Slot {
    UP chr{}, behavior{}, beast{}; std::uint64_t handle{}, mount{}; pose::Want want{}; Ms hideAt{}; float hideW{};
    bool hang{}; carry::Limb limb{};   // hang: carried in a beast's mouth, limb instead of want
    float& W() noexcept { return hang ? limb.w : want.w; }
    bool have{}, put{}; float upright{1}, gap{}, asked{}; U32 wrote{}, kept{}, missed{};
    pose::Bone native[pose::Bones], last[pose::Bones], out[pose::Bones];
};
inline Slot slots[kRiders]{}; inline SRWLOCK gate = SRWLOCK_INIT; inline std::atomic<UP> before{}; inline std::atomic<U32> faults{};
inline pose::Bone* PoseOf(UP chr, UP behavior, int want = pose::Bones, int* count = nullptr) noexcept {
    if (!behavior || Read<UP>(behavior) != imageBase + kBehaviorVtable || Read<UP>(behavior + 8) != chr) return nullptr;
    const UP holder = Read<UP>(behavior + 0x10), hkb = holder ? Read<UP>(holder + 0x30) : 0; if (!hkb || Read<UP>(hkb) != imageBase + kHkbVtable) return nullptr;
    const UP q = Read<UP>(hkb + 0x38), p = q ? Read<UP>(q) : 0; if (!p) return nullptr;
    const U32 tracks = Read<U32>(p + 4); const int bones = Read<std::int16_t>(p + 0x52), at = Read<int>(p + 0x54); if (count) *count = bones;
    if (tracks < 3 || tracks > 64 || bones != want || at < 0x70 || at > 0x10000 || (at & 15) || (Read<U8>(p + 0x60) & 1)) return nullptr;
    return reinterpret_cast<pose::Bone*>(p + UP(at));
}
// The retargeter writes a 150-track player pose. Bone count alone cannot identify the rig.
// Same setup chain as the pose plugin. Fail closed on a missing or changing allocation.
inline bool RiderRig(UP chr, UP behavior) noexcept {
    __try {
        if (Read<UP>(chr) != imageBase + SN::PlayerVtable) return false;
        const UP holder = Read<UP>(behavior + 0x10), hkb = holder ? Read<UP>(holder + 0x30) : 0;
        const UP setup = hkb && Read<UP>(hkb) == imageBase + kHkbVtable ? Read<UP>(hkb + 0x90) : 0;
        const UP sk = setup && Read<UP>(setup) == imageBase + 0x2df16d0 ? Read<UP>(setup + 0x28) : 0;
        if (!sk || Read<UP>(sk) != imageBase + 0x2c7a858) return false;
        for (UP off = 0x18; off <= 0x70; off += 8) {
            const UP at = sk + off;
            if (Read<int>(at + 8) != pose::Bones || Read<int>(at + 24) != pose::Bones) continue;
            if ((Read<U32>(at + 12) & 0x3fffffffu) < pose::Bones || (Read<U32>(at + 28) & 0x3fffffffu) < pose::Bones) continue;
            const UP parents = Read<UP>(at), names = Read<UP>(at + 16);
            if (!parents || !names || std::memcmp(reinterpret_cast<const void*>(parents), pose::Parent, sizeof pose::Parent)) continue;
            struct KeyBone { int index; const char* name; };
            static constexpr KeyBone keys[] = {{7,"RootPos"},{8,"Pelvis"},{10,"L_Thigh"},{30,"R_Thigh"},
                {15,"L_Foot"},{35,"R_Foot"},{47,"Spine"},{50,"Spine2"},{61,"L_Hand"},{102,"R_Hand"},{85,"Neck"}};
            for (const auto& key : keys) {
                const UP name = Read<UP>(names + 16 * key.index) & ~UP(1);
                if (!name || std::memcmp(reinterpret_cast<const void*>(name), key.name, std::strlen(key.name)+1)) return false;
            }
            return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return false;
}
inline void Before(Slot& x) noexcept {
    x.put = false; const UP world = SN::World();
    if (!world || SN::Resolve(world, x.handle) != x.chr) { x.chr = 0; return; }
    if (x.hideAt) { x.W() = x.hideW * (1 - float(Clock() - x.hideAt) / 150.f); if (!(x.W() > 0)) x.W() = 0; }
    pose::Bone* p = PoseOf(x.chr, x.behavior); if (!p) { ++x.missed; x.have = false; if (x.hideAt) x.chr = 0; return; }
    const bool same = x.have && !memcmp(p, x.last, sizeof x.last);                      // the engine skipped this character's animation this frame
    if (same) ++x.kept;
    else if (x.hang ? pose::Sane(p) : (pose::FinitePose(p) && RiderRig(x.chr,x.behavior)
        && (pose::OriginalWaist(p) || pose::RiderProportions(p))))
        memcpy(x.native, p, sizeof x.native);
    else { ++x.missed; x.have = false; return; }
    x.upright = pose::Upright(x.native);
    if (x.W() <= 0) { if (same) memcpy(p, x.native, sizeof x.native); x.have = false; if (x.hideAt) x.chr = 0; return; }
    // the turn as it is on screen now: the placing and this callback need not be in the same frame
    if (!x.hang && SN::Resolve(world, x.mount) == x.beast) {
        const float a = SN::Yaw(x.chr), b = SN::Yaw(x.beast);
        if (std::isfinite(a) && std::isfinite(b)) { x.want.turn = std::remainder(a - b, 2 * 3.14159265f); x.gap = std::max(x.gap, std::fabs(std::remainder(x.want.turn - x.asked, 2 * 3.14159265f))); }
    }
    if (x.hang) carry::Compose(x.native, x.limb, x.out); else pose::Compose(x.native, x.want, x.out);
    memcpy(p, x.out, sizeof x.out); x.put = true; ++x.wrote;
}
inline void After(Slot& x) noexcept { if (!x.put) return; const pose::Bone* p = PoseOf(x.chr, x.behavior); x.have = p != nullptr; if (p) memcpy(x.last, p, sizeof x.last); }
// ---- the beast that carries somebody: its neck and jaws (BeastCarry.h), the rest of the pose stays the game's
struct Snout {
    UP chr{}, behavior{}; std::uint64_t handle{}; carry::Neck want{}, from{}; Ms looseAt{}, at{}; float extra{}; bool have{}, put{}; int bones{}; U32 wrote{}, kept{}, missed{};
    pose::Bone native[carry::DogBones], last[carry::DogBones], out[carry::DogBones];
};
inline Snout snouts[6]{};
inline void Before(Snout& x) noexcept {
    x.put = false; const UP world = SN::World(); if (!world || SN::Resolve(world, x.handle) != x.chr) { x.chr = 0; return; }
    const Ms now = Clock(); const float dt = x.at && now > x.at ? std::min(float(now - x.at) / 1000.f, .1f) : 0.f; x.at = now;
    if (x.looseAt) { const float u = std::max(0.f, 1 - float(now - x.looseAt) / 300.f); x.want = x.from; x.want.lift *= u; x.want.jaws *= u; for (float& m : x.want.more) m *= u; }
    pose::Bone* p = PoseOf(x.chr, x.behavior, carry::DogBones, &x.bones); if (!p) { ++x.missed; x.have = false; if (x.looseAt) x.chr = 0; return; }
    const bool same = x.have && !memcmp(p, x.last, sizeof x.last);
    if (same) ++x.kept; else if (carry::Dog(p)) memcpy(x.native, p, sizeof x.native); else { ++x.missed; x.have = false; return; }
    if (x.want.lift <= 0 && x.want.jaws <= 0) { if (same) memcpy(p, x.native, sizeof x.native); x.have = false; x.extra = 0; if (x.looseAt) x.chr = 0; return; }
    x.extra = carry::Clear(x.native, x.want, x.extra, dt); memcpy(x.out, x.native, sizeof x.out); carry::Raise(x.native, x.want, x.extra, x.out); memcpy(p, x.out, sizeof x.out); x.put = true; ++x.wrote;
}
inline void After(Snout& x) noexcept { if (!x.put) return; const pose::Bone* p = PoseOf(x.chr, x.behavior, carry::DogBones); x.have = p != nullptr; if (p) memcpy(x.last, p, sizeof x.last); }
inline void Shape(bool after) noexcept {
    if (!poseOn) return;
    if (after) ::echo_release::mirror::Shape(true);      // 残影释放 (EchoPose.h): around the others here, the pose as it is on screen, seat and all
    AcquireSRWLockExclusive(&gate);
    __try { for (auto& x : slots) if (x.chr) { if (after) After(x); else Before(x); } for (auto& x : snouts) if (x.chr) { if (after) After(x); else Before(x); } }
    __except (EXCEPTION_EXECUTE_HANDLER) { for (auto& x : slots) x.chr = 0; for (auto& x : snouts) x.chr = 0; if (faults.fetch_add(1) >= 2) poseOn = false; }
    king::Lay(after); toss::Lay(after);
    ReleaseSRWLockExclusive(&gate);
    if (!after) ::echo_release::mirror::Shape(false);
}
inline UP __fastcall EndFrame(UP a, UP b, UP c, UP d) {
    Shape(false); const UP r = reinterpret_cast<UP(__fastcall*)(UP, UP, UP, UP)>(before.load())(a, b, c, d); Shape(true); return r;
}
// Taken at the first ride, so we run in front of everything else on this slot (the pose DLL takes it at start-up).
inline bool Hook() noexcept {
    static bool tried{}; if (tried) return poseOn; tried = true;
    const UP bad = FirstBad(kEndGuards); UP was{}; bool ok{};
    if (!bad) __try {
        auto* slot = reinterpret_cast<UP*>(imageBase + kEndSlotRva); DWORD old{}, unused{}; was = *slot;
        if (was && VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) {
            before = was; ok = InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(slot), LONG64(reinterpret_cast<UP>(&EndFrame)), LONG64(was)) == LONG64(was);
            VirtualProtect(slot, sizeof *slot, old, &unused);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    poseOn = ok; Log("BEAST_RIDE_POSE|hook=%u|guard=%llx|behind=%p|vanilla=%u", unsigned(ok), static_cast<unsigned long long>(bad), reinterpret_cast<void*>(was), unsigned(was == imageBase + kEndRva));
    return ok;
}
inline Slot* SlotFor(const SN::Identity& t) noexcept {   // under the gate
    for (auto& x : slots) if (x.chr == t.actor && x.handle == t.handle) return &x;
    for (auto& x : slots) if (!x.chr) { x.have = x.put = false; x.upright = 1; x.gap = 0; x.wrote = x.kept = x.missed = 0; return &x; }
    return nullptr;
}
inline void Hang(const SN::Identity& t, const carry::Limb& w) noexcept {
    AcquireSRWLockExclusive(&gate);
    if (Slot* at = SlotFor(t)) { at->chr = t.actor; at->handle = t.handle; at->behavior = t.behavior; at->hang = true; at->limb = w; at->hideAt = 0; }
    ReleaseSRWLockExclusive(&gate);
}
inline void Jaws(const SN::Identity& t, const carry::Neck& n) noexcept {
    AcquireSRWLockExclusive(&gate); Snout* at{};
    for (auto& x : snouts) if (x.chr == t.actor && x.handle == t.handle) at = &x;
    if (!at) for (auto& x : snouts) if (!x.chr) { at = &x; x.have = x.put = false; x.extra = 0; x.at = 0; x.wrote = x.kept = x.missed = 0; break; }
    if (at) { at->chr = t.actor; at->handle = t.handle; at->behavior = t.behavior; at->want = n; at->looseAt = 0; }
    ReleaseSRWLockExclusive(&gate);
}
inline void Loose(UP chr) noexcept {   // lets go by itself
    AcquireSRWLockExclusive(&gate); for (auto& x : snouts) if (x.chr == chr && !x.looseAt) { x.looseAt = Clock(); x.from = x.want; } ReleaseSRWLockExclusive(&gate);
}
struct Jawing { int bones{}; float extra{}; U32 wrote{}, kept{}, missed{}; };
inline Jawing Jawed(UP chr) noexcept {
    Jawing j{}; AcquireSRWLockExclusive(&gate); for (auto& x : snouts) if (x.chr == chr) { j = {x.bones, x.extra, x.wrote, x.kept, x.missed}; x.wrote = x.kept = x.missed = 0; } ReleaseSRWLockExclusive(&gate); return j;
}
inline void Show(const SN::Identity& t, UP beast, const pose::Want& w) noexcept {
    AcquireSRWLockExclusive(&gate);
    if (Slot* at = SlotFor(t)) {
        at->chr = t.actor; at->handle = t.handle; at->behavior = t.behavior; at->beast = beast; at->mount = Read<std::uint64_t>(beast + 8);
        at->want = w; at->asked = w.turn; at->hideAt = 0; at->hang = false;
    }
    ReleaseSRWLockExclusive(&gate);
}
inline void Hide(UP chr) noexcept {   // fades out by itself; a character that is gone drops out at the next frame
    AcquireSRWLockExclusive(&gate);
    for (auto& x : slots) if (x.chr == chr && !x.hideAt) { x.hideAt = Clock(); x.hideW = x.W(); }
    ReleaseSRWLockExclusive(&gate);
}
struct Look { float upright{1}, gap{}; U32 wrote{}, kept{}, missed{}; };
inline Look Seen(UP chr, bool clear) noexcept {
    Look l{}; AcquireSRWLockExclusive(&gate);
    for (auto& x : slots) if (x.chr == chr) { l = {x.upright, x.gap, x.wrote, x.kept, x.missed}; if (clear) { x.gap = 0; x.wrote = x.kept = x.missed = 0; } }
    ReleaseSRWLockExclusive(&gate); return l;
}
}   // namespace body
