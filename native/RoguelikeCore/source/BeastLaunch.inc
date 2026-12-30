// 蓄力发射, what the launch does to the game around it (when, how far and how it looks: BeastCarry.h; the flight of one ally: BeastCarry.inc). Included by
// BeastRide.inc inside namespace beast_ride, after BeastChew.inc.
//   Probe   the game's own ray against the ground and the walls (undertaker_blink)
//   Bodies  the enemies around the beast when it lets go; the ally stops at the first one in its way
//   Blast   on the owner's machine: 8975108 on the beast fires one bullet, which JiahaoSpawnHook puts where the ally came down. The blow is the beast's own
//           (AtkParam_Npc, tagged like its roar and its claws), so whatever makes those stronger makes it stronger. It is worth 18% of the health its
//   Breath  41003041 on the mouth while it charges: the air it draws in, on every machine. From LeastMs on, when letting go throws, it has a ring of air bursting out and three strands turning round the head: those layers wait .75 s in the effect itself
//   Ring    the sound of that moment, on every machine
//   Cry     the beast's own voice as its head whips out, and the sweep of it as the ally leaves: what its heavy attack a000_003007 has, on every machine
//   Trail   41003040 along the way and the dust of a slam at its end, on every machine (relic_sys::hawk)
namespace carry {
inline constexpr U32 kBlast = 8975108u, kTrail = 41003040u, kBreath = 41003041u, kDust = 143014u;
inline constexpr UP kAttackRate = 0x38;
namespace fx = ::relic_sys::hawk;
inline int Probe(const V& a, const V& b, float& f, V& n) noexcept {
    namespace UB = ::undertaker_blink; if (!UB::Abi()) return -1; UB::Vec up{}; const int hit = UB::Ray({a.x, a.y, a.z, 1}, {b.x, b.y, b.z, 1}, f, up); n = {up.x, up.y, up.z}; return hit;
}
struct Foe { UP chr{}; std::uint64_t handle{}; float r{}, h{}; };
inline constexpr int kFoes = 24;
inline int Foes(UP world, UP beast, const Position& from, float metres, Foe (&out)[kFoes]) noexcept {   // the nearest ones first come, first kept: 24 is far more than stand in one way
    namespace B = ::relic_sys::blaidd; int k = 0;
    __try {
        for (U32 g = 0; g < B::kChrSetGroups && k < kFoes; ++g) {
            const UP set = Read<UP>(world + B::kChrSets + g * 8), vt = set ? Read<UP>(set) : 0; if (!vt || (vt != imageBase + B::kChrSetVt && vt != imageBase + B::kOpenFieldChrSetVt)) continue;
            const U32 n = Read<U32>(set + 0x10); const UP table = Read<UP>(set + 0x18); if (!table || n > 4096) continue;
            for (U32 i = 0; i < n && k < kFoes; ++i) {
                const UP chr = Read<UP>(table + UP(i) * 16); if (!chr || chr == beast || Read<UP>(chr) != imageBase + SN::EnemyVtable || B::Friendly(Read<U8>(chr + B::kTeam))) continue;
                const auto r = SN::ReadActor(world, chr); if (!r.valid || !r.hp || !SN::Finite(r.point) || Dist(r.point, from) > metres) continue;
                const UP fn = Read<UP>(Read<UP>(chr) + 0x1A0), row = fn ? Read<UP>(reinterpret_cast<UP(__fastcall*)(UP)>(fn)(chr)) : 0; float h = row ? Read<float>(row + 0x14) : 0.f, w = row ? Read<float>(row + 0x18) : 0.f;   // NpcParam hitHeight, hitRadius
                if (!(h > 0 && h < 60)) h = 1.8f; if (!(w > 0 && w < 20)) w = .4f; out[k++] = {chr, r.identity.handle, w, h};
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { return k; }
    return k;
}
inline int Bodies(UP world, const Foe (&in)[kFoes], int n, Body (&out)[kFoes]) noexcept {   // where they are now
    int k = 0; for (int i = 0; i < n; ++i) if (SN::Resolve(world, in[i].handle) == in[i].chr) { const Position p = SN::CurrentPoint(in[i].chr); if (SN::Finite(p)) out[k++] = {{p.x, p.y, p.z}, in[i].r, in[i].h}; }
    return k;
}
inline float Growth(UP beast) noexcept {   // the attack of the beast's level row: ours 1..30, or the game's own
    __try {
        const UP m = Read<UP>(beast + 0x190); if (!m || Read<UP>(m + 0x10) != beast) return 1; unsigned guard = 0;
        for (UP n = Read<UP>(m + 8); n && guard < 4096; n = Read<UP>(n + 0x38), ++guard) {
            const U32 id = Read<U32>(n + 8); if ((id - 1264128u >= 30u && id - 707200u >= 60u) || (Read<U32>(n + 0x68, ~0u) & 0x800C0003u)) continue;
            const UP row = Read<UP>(n); const float f = row ? Read<float>(row + kAttackRate) : 0.f; if (f >= 1 && f < 100) return f;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {} return 1;
}
inline void Blast(UP world, UP beast, UP lord, const V& at) noexcept {   // lord: the player whose beast it is
    __try {
        const auto r = SN::ReadActor(world, lord); if (!r.valid || !r.maximumHp || !SN::Finite({at.x, at.y, at.z, 1})) { Log("BEAST_LAUNCH_BLAST|ok=0|owner=%u", unsigned(r.valid)); return; }
        const float grown = Growth(beast); const U32 worth = Worth(r.maximumHp, grown); const UP row = ::ut_quake::lookup ? ::ut_quake::Row(0, int(kBlast)) : 0; bool set{};
        if (row && Read<U8>(row + ::ut_quake::Sub1) == 106) { *reinterpret_cast<std::uint16_t*>(row + ::ut_quake::AtkPhysOff) = std::uint16_t(worth); set = Read<std::uint16_t>(row + ::ut_quake::AtkPhysOff) == worth; }   // 106: the roar's own tag, i.e. really this row
        const bool placed = ::quest::jiahao::cam::spawnHooked.load();
        if (placed) { ::jiahao_spawn::BlastArm(Read<UP>(beast + 8), {at.x, at.y, at.z, 1}, GetTickCount64()); SN::ApplyHere(beast, kBlast); }
        static U32 said{}; if (++said <= 60) Log("BEAST_LAUNCH_BLAST|ok=%u|hp_max=%u|grown=%.3f|attack=%u|row=%u|at=%.1f,%.1f,%.1f", unsigned(placed), r.maximumHp, double(grown), worth, unsigned(set), double(at.x), double(at.y), double(at.z));
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("BEAST_LAUNCH_FAULT"); }
}
struct Tone { U32 type, id; };                                                         // 1: a character's own, Play_c%09d in its bank (hero08: loaded with the Executor)
inline constexpr Tone kRoar{1, 808004}, kSweep{1, 807110}; inline constexpr int kSweepAt = 410; inline constexpr UP kSayRva = 0x4c4450, kSaidRva = 0x183460;
inline constexpr NativeGuard kVoiceGuards[] = {   // 0x4c4450(handle, character, tone, dummy, with it): how the game plays a TAE 129 with no slot (0x40f26e); 0x183460 lets go of the handle
    {kSayRva, 24, {0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x55,0x56,0x57,0x41,0x56,0x41,0x57,0x48,0x8b,0xec,0x48,0x81,0xec,0x80}},
    {kSaidRva, 24, {0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x57,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0x48,0x8b,0x39,0x48,0x85,0xff}},
};
// While it charges: breath going in (it swells over a second by itself, and is longer than the charge may be) and a low growl, on every machine. 0xee6eb0 is how the game ends a sound that has a slot (0x4c4b95).
inline constexpr Tone kDraw{1, 807113}, kGrowl{1, 808005}; inline constexpr int kDrawAt = 430; inline constexpr UP kHushRva = 0xee6eb0;
inline constexpr NativeGuard kHushGuards[] = {{kHushRva, 13, {0x48,0x8b,0x09,0x48,0x85,0xc9,0x0f,0x85,0x84,0x0a,0x00,0x00,0xc3}}, {0xee7940, 5, {0xc6,0x41,0x52,0x04,0xc3}}};
inline void Hush(UP (&hum)[2], Ms& at) noexcept {
    at = 0; for (UP& h : hum) if (h) __try { Fn<void(__fastcall*)(UP*)>(kHushRva)(&h); Fn<void(__fastcall*)(UP*)>(kSaidRva)(&h); h = 0; } __except (EXCEPTION_EXECUTE_HANDLER) { h = 0; body::humOn = false; Log("BEAST_LAUNCH_HUSH_FAULT"); }
}
inline void Hum(UP (&hum)[2], Ms& at, UP beast, Ms now) noexcept {
    if (at) return; at = now;
    if (body::voiceOn && body::humOn) __try {
        const auto say = Fn<UP(__fastcall*)(UP*, UP, const Tone*, const int*, U8)>(kSayRva); const int none = -1; say(&hum[0], beast, &kDraw, &kDrawAt, 1); say(&hum[1], beast, &kGrowl, &none, 1);
        static U32 said{}; if (++said <= 40) Log("BEAST_LAUNCH_HUM|draw=%u|growl=%u", unsigned(hum[0] != 0), unsigned(hum[1] != 0));
    } __except (EXCEPTION_EXECUTE_HANDLER) { body::humOn = false; Log("BEAST_LAUNCH_HUM_FAULT"); }
}
inline void Cry(UP beast, bool sweep) noexcept {
    if (!body::voiceOn) return;
    __try {
        UP handle{}; const Tone tone = sweep ? kSweep : kRoar; const int dmy = sweep ? kSweepAt : -1; Fn<UP(__fastcall*)(UP*, UP, const Tone*, const int*, U8)>(kSayRva)(&handle, beast, &tone, &dmy, 1); const bool ok = handle != 0;
        Fn<void(__fastcall*)(UP*)>(kSaidRva)(&handle); static U32 said{}; if (++said <= 40) Log("BEAST_LAUNCH_CRY|id=%u|ok=%u", tone.id, unsigned(ok));
    } __except (EXCEPTION_EXECUTE_HANDLER) { body::voiceOn = false; Log("BEAST_LAUNCH_CRY_FAULT"); }
}
inline constexpr Tone kReady{1, 809000};                                               // the Executor's own, in the same bank: a bright ring that carries over the breath and the growl
inline void Ring(UP beast) noexcept {
    if (!body::voiceOn) return;
    __try {
        UP handle{}; const int none = -1; Fn<UP(__fastcall*)(UP*, UP, const Tone*, const int*, U8)>(kSayRva)(&handle, beast, &kReady, &none, 1); const bool ok = handle != 0;
        Fn<void(__fastcall*)(UP*)>(kSaidRva)(&handle); static U32 said{}; if (++said <= 40) Log("BEAST_LAUNCH_READY|id=%u|ok=%u", kReady.id, unsigned(ok));
    } __except (EXCEPTION_EXECUTE_HANDLER) { body::voiceOn = false; Log("BEAST_LAUNCH_CRY_FAULT"); }
}
inline void Dust(const V& floor, float yaw) noexcept { if (const UP me = LocalPlayer()) (void)fx::Once(me, kDust, {floor.x, floor.y, floor.z, 1}, yaw); }
inline void Wind(UP& h, U32 id, const V& at, float yaw, float pitch) noexcept {   // shows it, or carries it on
    const Position p{at.x, at.y, at.z, 1};
    if (!h) { if (const UP me = LocalPlayer()) h = fx::Show(me, id, {p.x, p.y, p.z, 1}, std::sin(yaw), std::cos(yaw)); }
    if (h) { fx::Pose q{}; q.pos = {p.x, p.y, p.z, 1}; q.yaw = yaw; q.pitch = pitch; (void)fx::Place(h, id, q); }
}
inline void Trail(UP& h, const V& at, float yaw, float pitch) noexcept { Wind(h, kTrail, at, yaw, pitch); }
inline void Breath(UP& h, const V& at, const V& out) noexcept { Wind(h, kBreath, at, std::atan2(out.x, out.z), std::atan2(out.y, std::sqrt(out.x * out.x + out.z * out.z))); }   // out: the way the muzzle points
inline void TrailEnd(UP& h, bool same) noexcept { if (h && same) fx::Drop(h, true); h = 0; }   // same: the world it was put into is still there
}   // namespace carry
