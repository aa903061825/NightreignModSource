//遗物大改: weapons above a player's own level cap  . A weapon's use level is
// EquipParamWeapon +0xE0 (s16 throwAtkRate: 白 1 / 蓝 3 / 紫 7 / 金 10); 苦行 caps at 7, so 金色 weapons never worked. Now a use
// level above the player's cap counts as the cap (苦行 Lv7 uses 金色; below 7 it still fails, as a 紫色 one would).
// Static RE, exe 9545e873: The game compares PlayerGameData +0x10C
// (its use level) with the row's s16 at four places:
//   0x140EA8FE0  meets(wrapper, data): 战技 (HKS env 262 -> PlayerIns vtable +0x288 = 0x14066D4B0) and the UI. Replaced whole
//                (a leaf; MeetsHook below does what it did, with the lowered number)
//   0x1406D00E9  inside 0x1406D0080(data, weaponId), 10 attack / defence callers (lowStatus_AtkPowDown, stamina, parry, ...)
//   0x1406CF582  inside 0x1406CF4C0, guard repel
//  0x1408F5A4F the 「需要等级 N」 message: N = the lowered number (the local player's; the message is the local player's)
// Who: a table of PlayerGameData* -> cap, rebuilt on the game thread every 250 ms in a run: this player when its run has an
// engine (eng::on, eng::Cap) and each teammate here whose 核心遗物 works in this room (peers mates + copies, Works() as for
// our own). Every machine lowers the same players, so none disagrees about a teammate. 一掷千金: lower just the unlocked band (<=7 after 3 spins, all after 6).
namespace wlv {
inline constexpr int kTop = 10;   // 金色: the highest use level
inline constexpr UP MeetsRva = 0xEA8FE0, AtkRva = 0x6D00E9, AtkBack = 0x6D00F2, RepelRva = 0x6CF582, RepelFail = 0x6CF666,
                    RepelBack = 0x6CF58E, MsgRva = 0x8F5A4F, MsgBack = 0x8F5A56;
inline constexpr U8 MeetsBytes[] = {0x48, 0x8B, 0xC1, 0x48, 0x85, 0xD2, 0x74, 0x21, 0x80, 0xBA, 0x10, 0x07, 0x00, 0x00, 0x00, 0x74, 0x1B, 0x48,
    0x8B, 0x41, 0x08, 0x48, 0x85, 0xC0, 0x74, 0x07, 0x0F, 0xBF, 0x80, 0xE0, 0x00, 0x00, 0x00, 0x39, 0x82, 0x0C, 0x01, 0x00, 0x00, 0x7D, 0x24,
    0x32, 0xC0, 0xC3, 0x8B, 0x8A, 0x0C, 0x01, 0x00, 0x00, 0x85, 0xC9, 0x7F, 0x03, 0x8B, 0x4A, 0x68, 0x48, 0x8B, 0x40, 0x08, 0x48, 0x85, 0xC0,
    0x74, 0x07, 0x0F, 0xBF, 0x80, 0xE0, 0x00, 0x00, 0x00, 0x3B, 0xC8, 0x7C, 0xDC, 0xB0, 0x01, 0xC3};   // 0x140EA8FE0..0x140EA902F
inline constexpr size_t kMeetsCopy = 6;                                  // mov rax,rcx ; test rdx,rdx
inline constexpr U8 AtkBytes[] = {0x39, 0x87, 0x0C, 0x01, 0x00, 0x00, 0x0F, 0x9D, 0xC0};                      // cmp [rdi+10Ch],eax ; setge al
inline constexpr U8 RepelBytes[] = {0x39, 0x87, 0x0C, 0x01, 0x00, 0x00, 0x0F, 0x8C, 0xD8, 0x00, 0x00, 0x00};  // cmp [rdi+10Ch],eax ; jl 0x1406CF666
inline constexpr U8 MsgBytes[] = {0x0F, 0xBF, 0xB8, 0xE0, 0x00, 0x00, 0x00};                                // movsx edi,word ptr [rax+0E0h]
inline constexpr U8 RowRead[] = {0x0F, 0xBF, 0x80, 0xE0, 0x00, 0x00, 0x00};                                 // movsx eax,word ptr [rax+0E0h], before Atk / Repel
// Core near page after RelicItems' group stub (..0xFB80), checked zero
inline constexpr UP MeetsRelay = 0xFB80, AtkStub = 0xFB90, RepelStub = 0xFBD0, MsgStub = 0xFC20, NearEnd = 0xFC50;

struct Limit { int cap{0}, through{0}; };
struct Ent { volatile UP data; Limit limit; };
static_assert(sizeof(Ent) == 16 && offsetof(Ent, limit) == 8 && offsetof(Limit, through) == 4);
inline Ent table[9]{};               // [8] stays zero: the stubs stop at the first empty one
inline Limit local{};                // the message's (through 0: none)
inline Limit Rule(int e, U8 stage) noexcept {
    if (e == eng::Gamble) return {0, stage == 2 ? 32767 : stage == 1 ? 7 : 0};
    return eng::Cap(e) < kTop ? Limit{eng::Cap(e), 32767} : Limit{};
}
inline int Required(Limit l, int req) noexcept { return req <= l.through ? std::min(req, l.cap) : req; }
inline std::atomic<bool> meetsOn{}, atkOn{}, repelOn{}, msgOn{};
inline std::atomic<U32> lowered{};
inline std::uint64_t at = 0; inline U32 sig = 0;

inline int Need(UP data, int req) noexcept {
    for (const Ent& e : table) { const UP d = e.data; if (!d) break; if (d == data) return Required(e.limit, req); }
    return req;
}
// 0x140EA8FE0(wrapper, data) as the game has it, with the lowered use level
inline bool __fastcall MeetsHook(UP w, UP data) noexcept {
    if (!data) return false;
    int lv = *reinterpret_cast<const int*>(data + 0x10C);
    if (*reinterpret_cast<const U8*>(data + 0x710) == 0 && lv <= 0) lv = *reinterpret_cast<const int*>(data + 0x68);
    const UP row = *reinterpret_cast<const UP*>(w + 8);
    const int req = row ? *reinterpret_cast<const std::int16_t*>(row + 0xE0) : 0, need = Need(data, req);
    if (need < req && lv >= need && lv < req && lowered.fetch_add(1, std::memory_order_relaxed) < 20)
        Log("RELIC_WEAPON_LEVEL|meets|level=%d|row=%d|now=%d", lv, req, need);
    return lv >= need;
}
// Keep the existing stub boundaries. Signed s16 requirement is already sign-extended.
inline void Lower(Code& c) noexcept {
    c.bytes({0x51, 0x48, 0xB9}); c.u64(reinterpret_cast<UP>(table)); // push rcx ; mov rcx,table
    c.bytes({0x48, 0x83, 0x39, 0x00, 0x74, 0x17});                 // L: end -> D
    c.bytes({0x48, 0x39, 0x39, 0x74, 0x06});                       // cmp [rcx],rdi ; je hit
    c.bytes({0x48, 0x83, 0xC1, 0x10, 0xEB, 0xEF});                 // next ; jmp L
    c.bytes({0x3B, 0x41, 0x0C, 0x7F, 0x07});                       // hit: req > through -> D
    c.bytes({0x3B, 0x41, 0x08, 0x0F, 0x4F, 0x41, 0x08});           // eax = min(eax,cap)
    c.bytes({0x59});                                               // D: pop rcx
}
inline void LowerMessage(Code& c) noexcept {
    c.bytes({0x51, 0x48, 0xB9}); c.u64(reinterpret_cast<UP>(&local));
    c.bytes({0x3B, 0x79, 0x04, 0x7F, 0x05});  // cmp edi,[rcx+4] ; jg done
    c.bytes({0x3B, 0x39, 0x0F, 0x4F, 0x39, 0x59});  // edi = min(edi,[rcx]) ; done: pop rcx
}
inline void Prepare(U8* memory, UP start, std::vector<Patch>& patches) noexcept {
    bool clean = true; for (UP i = MeetsRelay; i < NearEnd; ++i) clean &= memory[i] == 0;
    if (!clean) { Log("RELIC_WEAPON_LEVEL_PREPARE|near_page_used"); return; }
    if (ExactGuard(MeetsRva, MeetsBytes, sizeof MeetsBytes)) {
        Code r; r.absolute(reinterpret_cast<UP>(&MeetsHook));
        if (r.b.size() <= AtkStub - MeetsRelay) {
            memcpy(memory + MeetsRelay, r.b.data(), r.b.size());
            auto p = JumpPatch(imageBase + MeetsRva, MeetsBytes, kMeetsCopy, start + MeetsRelay);
            if (p.address) { patches.push_back(p); meetsOn = true; }
        }
    }
    if (ExactGuard(AtkRva - sizeof RowRead, RowRead, sizeof RowRead) && ExactGuard(AtkRva, AtkBytes, sizeof AtkBytes)) {
        Code c; Lower(c); c.bytes({0x39, 0x87, 0x0C, 0x01, 0x00, 0x00, 0x0F, 0x9D, 0xC0}); c.absolute(imageBase + AtkBack);
        if (c.b.size() <= RepelStub - AtkStub) {
            memcpy(memory + AtkStub, c.b.data(), c.b.size());
            auto p = JumpPatch(imageBase + AtkRva, AtkBytes, sizeof AtkBytes, start + AtkStub);
            if (p.address) { patches.push_back(p); atkOn = true; }
        }
    }
    if (ExactGuard(RepelRva - sizeof RowRead, RowRead, sizeof RowRead) && ExactGuard(RepelRva, RepelBytes, sizeof RepelBytes)) {
        Code c; Lower(c); c.bytes({0x39, 0x87, 0x0C, 0x01, 0x00, 0x00, 0x7D, 0x0E});   // cmp [rdi+10Ch],eax ; jge pass
        c.absolute(imageBase + RepelFail); c.absolute(imageBase + RepelBack);
        if (c.b.size() <= MsgStub - RepelStub) {
            memcpy(memory + RepelStub, c.b.data(), c.b.size());
            auto p = JumpPatch(imageBase + RepelRva, RepelBytes, sizeof RepelBytes, start + RepelStub);
            if (p.address) { patches.push_back(p); repelOn = true; }
        }
    }
    if (ExactGuard(MsgRva, MsgBytes, sizeof MsgBytes)) {
        Code c; c.bytes({0x0F, 0xBF, 0xB8, 0xE0, 0x00, 0x00, 0x00});               // movsx edi,word ptr [rax+0E0h]
        LowerMessage(c); c.absolute(imageBase + MsgBack);
        if (c.b.size() <= NearEnd - MsgStub) {
            memcpy(memory + MsgStub, c.b.data(), c.b.size());
            auto p = JumpPatch(imageBase + MsgRva, MsgBytes, sizeof MsgBytes, start + MsgStub);
            if (p.address) { patches.push_back(p); msgOn = true; }
        }
    }
    Log("RELIC_WEAPON_LEVEL_PREPARE|meets=%u|attack=%u|repel=%u|message=%u", unsigned(meetsOn.load()), unsigned(atkOn.load()), unsigned(repelOn.load()), unsigned(msgOn.load()));
}
// game thread, every RelicSystem tick (250 ms here)
inline void Refresh(UP chr, bool inRun, std::uint64_t now) noexcept {
    if (!meetsOn.load(std::memory_order_relaxed) && !atkOn.load(std::memory_order_relaxed)) return;
    if (now - at < 250) return; at = now;
    UP data[8]{}; Limit limits[8]{}, mine{}; int n = 0;
    if (inRun) {
        if (chr && eng::on.load(std::memory_order_acquire) && eng::cur.e >= 0) {
            const UP d = Read<UP>(chr + 0x5A0);
            const Limit own = Rule(eng::cur.e, peers::WeaponStage(::lottery::runSpins.load()));
            if (d && own.through) { mine = own; data[n] = d; limits[n++] = mine; }
        }
        const UP world = sinner_native::World();
        AcquireSRWLockShared(&peers::lock);
        for (U32 i = 0; i < peers::mateN && n < 8; ++i) {
            const relic_api::Peer& p = peers::mates[i].p;
            if (!((p.has >> kCoreSlot) & 1)) continue;
            Rec r = p.rec[kCoreSlot];
            if (!r.core || r.engine >= kCoreEngines) continue;
            const auto& mate = peers::mates[i];
            const Limit other = Rule(r.engine, mate.run && mate.run == peers::s.run ? mate.weaponStage : 0);
            if (!other.through) continue;
            if ((p.bad >> kCoreSlot) & 1) r.flags = static_cast<U8>(r.flags | relic_api::FlagBad);
            if (!Works(r)) continue;
            UP actor = 0;
            for (const auto& c : peers::copies) if (c.steam == p.steam && peers::Here(world, c)) actor = c.actor;
            const UP d = actor ? Read<UP>(actor + 0x5A0) : 0;
            if (d) { data[n] = d; limits[n++] = other; }
        }
        ReleaseSRWLockShared(&peers::lock);
    }
    U32 h = 2166136261u;
    for (int i = 0; i < n; ++i) h = (h ^ static_cast<U32>(data[i] ^ (data[i] >> 32)) ^ static_cast<U32>(limits[i].cap) ^ (static_cast<U32>(limits[i].through) << 16)) * 16777619u;
    if (h == sig && local.cap == mine.cap && local.through == mine.through) return;
    sig = h;
    for (int i = n; i < 8; ++i) table[i].data = 0;        // the end first: a stub reading now stops early, never at a stale one
    for (int i = n - 1; i >= 0; --i) { table[i].limit = limits[i]; table[i].data = data[i]; }
    local = mine;
    Log("RELIC_WEAPON_LEVEL|players=%d|own_cap=%d|through=%d", n, mine.cap, mine.through);
}
} // namespace wlv
