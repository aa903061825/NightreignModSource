//   Who carries it   a hidden copy of a player (PlayerClone.h) on every machine, one for each side head: no armour, nothing in the left hand, in the right hand what that
//                    head's player holds. Its whole body is shrunk to a point, only the bone the weapon hangs on is put into the jaws and enlarged (BeastKing.h Wield)
//   Where            the copy is moved along in front of the beast, turned like it. The weapon is laid out from the beast's place to the copy's at the end of the
//                    animation, and both go on by the same step until they are drawn, so the weapon keeps to the mouth
//   Seen             only the right hand's weapon and only while the head sweeps: every part of the copy is switched off in its draw data (+0x230 bit 0) otherwise
//   Trail            effect 9780161 (the 执行者 blade's) through the copy's own TAE handler, as 残影释放 does: an event with a payload of ours, fed for as long as it swings
namespace king {
inline constexpr int kBearers = 6, kPartN = 31, kRight = 11, kRightEnd = 15;               // parts of an appearance model: 7..10 are the left hand's weapon, 11..14 the right hand's (up to four models of one weapon)
inline constexpr UP kDrawVtable = 0x2c8e8b8, kHandlerVtable = 0x2c10360, kArmVtable = 0x2c709f8, kPartVtables[] = {kArmVtable, 0x2c707e8, 0x2c70850, 0x2c708e0, 0x2c70990, 0x2c70a78};
inline constexpr int kBare[4] = {10000, 10100, 10200, 10300};
inline constexpr U32 kTrailFx = 9780161u; inline constexpr float kTrailFrom = .2f, kTrailTo = .52f;

// ---- the pose, under body::gate
struct Grasp { UP chr{}, behavior{}, beast{}; std::uint64_t handle{}; int stage{-1}, head{}; Steel steel{}; U32 posed{}, missed{}; Position grip{}, tip{}; float size{}; };
inline Grasp grasps[kBearers]{};
struct Axes { V x, y, z, t; };                                                            // a character's own directions and place in the world
inline bool AxesOf(UP chr, Axes& a) noexcept {
    const UP ctrl = Read<UP>(chr + 0x60); if (!ctrl) return false; const float* m = reinterpret_cast<const float*>(ctrl + 0x240);
    a = {{m[0], m[1], m[2]}, {m[4], m[5], m[6]}, {m[8], m[9], m[10]}, {m[12], m[13], m[14]}};
    for (const V* v : {&a.x, &a.y, &a.z}) if (!(std::fabs(Len(*v) - 1) < .02f)) return false; return std::isfinite(a.t.x + a.t.y + a.t.z);
}
inline V Out(const Axes& a, const V& p) noexcept { return Add(a.t, Add(Mul(a.x, p.x), Add(Mul(a.y, p.y), Mul(a.z, p.z)))); }
inline V In(const Axes& a, const V& p) noexcept { const V d = Sub(p, a.t); return {Dot(d, a.x), Dot(d, a.y), Dot(d, a.z)}; }
// b: the weapon in the beast's own pose; the same thing seen from the copy.
inline void Hand_(const Axes& beast, const Axes& copy, const Blade& b, V& at, Q& r) noexcept {
    at = In(copy, Out(beast, b.at)); r = pose::Unit(pose::Mul(pose::Inv(FromAxes(copy.x, copy.y, copy.z)), pose::Mul(FromAxes(beast.x, beast.y, beast.z), b.r)));
}
inline void Lay_() noexcept {
    for (auto& g : grasps) if (g.chr) {
        if (SN::Resolve(SN::World(), g.handle) != g.chr) { g.chr = 0; continue; }
        Bone* p = body::PoseOf(g.chr, g.behavior, Folk); if (!p) { ++g.missed; continue; }
        V at{}; Q r{0, 0, 0, 1}; float size = 0; Axes b{}, c{}; const Stage* x = g.stage >= 0 && g.stage < kStages ? &stages[g.stage] : nullptr;
        if (x && x->put && x->chr == g.beast && g.steel.Fits() && x->view.part[g.head].drawn > 0 && AxesOf(g.beast, b) && AxesOf(g.chr, c)) {
            const float* m = x->native[0].t; const Blade k = Grip(x->heads[g.head], {m[0], m[1], m[2]}, g.head, x->view.part[g.head], g.steel, x->view.size);
            Hand_(b, c, k, at, r); size = g.steel.size * Smooth(x->view.part[g.head].drawn); const V from = Out(b, k.at), to = Out(b, k.tip); g.grip = {from.x, from.y, from.z, 1}; g.tip = {to.x, to.y, to.z, 1};
        }
        Wield(p, at, r, size); g.size = size; ++g.posed;
    }
}
inline U32 armFaults{}; inline bool armOff{};
inline void Arms() noexcept {   // on its own: the necks go on without it
    if (armOff) return; __try { Lay_(); } __except (EXCEPTION_EXECUTE_HANDLER) { for (auto& g : grasps) g.chr = 0; if (++armFaults >= 3) armOff = true; }
}

// ---- what a player holds: the right hand's weapon, or the left one's when no jaw can hold the right one. source: how a shot asks for its power
struct Holding { int weapon{}, source{PC::kSourceNone}; Steel steel{}; };
inline bool RowOf(int weapon, int& kind, int& model) noexcept {
    if (weapon < 0 || !::recluse_latent::EquipAbiOk()) return false;
    __try {
        alignas(8) U8 w[0x40]{}; for (const int o : {0, 0x10, 0x18}) *reinterpret_cast<int*>(w + o) = -1;
        Fn<void(__fastcall*)(void*, int)>(::recluse_latent::kWeaponWrapRva)(w + 0x18, -1); Fn<void(__fastcall*)(void*, int)>(::recluse_latent::kWeaponRowRva)(w, int(U32(weapon) & 0x0FFFFFFFu));
        const UP row = *reinterpret_cast<UP*>(w + 8); if (!row) return false; kind = Read<std::uint16_t>(row + ::recluse_latent::kWepTypeOffset); model = Read<std::uint16_t>(row + 0xBC); return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline Holding InHand(UP who) noexcept {
    Holding h{}; const UP a = who ? Read<UP>(who + 0x670) : 0; if (!a) return h;
    for (const int right : {1, 0}) {
        const int slot = Read<int>(a + (right ? 8 : 4), -1), id = slot >= 0 && slot < 3 ? Read<int>(a + 0x9C + UP(2 * slot + right) * 4, -1) : -1; int kind{}, model{};
        if (id <= 0 || !RowOf(id, kind, model)) continue; const Steel w = SteelOf(kind, model); if (w.Fits()) return {id, right ? -1 : -2, w}; if (!h.weapon) h.weapon = id;
    }
    return h;
}

// ---- the copies
struct TrailWord { U32 fx; int dmy, second; U32 flags; U32 rest[4]; };                     // the payload of TAE type 96; the game knows an effect by its payload's address
#pragma warning(push)
#pragma warning(disable : 4324)
struct Bearer {
    PC::Slot slot{}; Id owner{}, id{}; int head{}; Holding hold{}; Ms wantedAt{}, lookAt{}, dressAt{}, tryAt{}, bornAt{}; int tries{}; bool dressed{}, up{}, fed{}, told{}, late{}, lived{}; U32 trails{};
    alignas(16) TrailWord trail{kTrailFx, 10300, -1, 0x00010100u, {}};
};
#pragma warning(pop)
inline Bearer bearers[kBearers]{}; inline bool trailOff{};
inline PC::Kit Kit() noexcept { auto k = ::recluse_tree::kCloneKit; k.tag = "KING"; k.spiritSp = k.protectSp; k.rightBlade = -1; k.summonMistSp = k.recallMistSp = 0; k.fadeFirst = k.fadeLast = 0; k.bulletSource = PC::kSourceNone; return k; }
inline Bearer* BearerOf(Id owner, int head, bool make) noexcept {
    for (auto& b : bearers) if (b.owner && b.owner == owner && b.head == head) return &b; if (!make || !owner) return nullptr;
    for (auto& b : bearers) if (!b.owner && !b.slot.actor) { b.owner = owner; b.head = head; return &b; } return nullptr;
}
inline void Drop(Bearer& b, UP world, const char* why, bool again = false) noexcept {
    AcquireSRWLockExclusive(&body::gate); grasps[&b - bearers].chr = 0; ReleaseSRWLockExclusive(&body::gate); body::Float(b.slot.actor, false);
    const Id owner = b.owner, id = b.id; const int head = b.head, tries = b.tries; const Ms tryAt = b.tryAt, wantedAt = b.wantedAt; const Holding hold = b.hold;
    if (b.slot.actor && !PC::Destroy(Kit(), b.slot, world, why)) { b.owner = 0; b.up = b.dressed = false; return; }   // the game refused: tried again by Tidy
    const Ms next = b.slot.nextSpawnTryMs; b = Bearer{}; b.slot.nextSpawnTryMs = next; if (again) { b.owner = owner; b.id = id; b.head = head; b.tries = tries; b.tryAt = tryAt; b.wantedAt = wantedAt; b.hold = hold; }
}
inline void Tidy(UP world, Ms now) noexcept {
    for (auto& b : bearers) if (b.slot.phase == PC::Phase::Retiring) Drop(b, world, "retry"); else if (b.owner && now - b.wantedAt > 300) Drop(b, world, "done");
}
// Its look, in both places the game keeps it: bare, the left hand empty, the weapon in the right one.
inline bool Dress(UP chr, int weapon) noexcept {
    __try {
        const UP data = Read<UP>(chr + 0x5A0), own = Read<UP>(chr + 0x670); if (Read<UP>(chr) != imageBase + SN::PlayerVtable || !data || !own) return false;
        for (const UP a : {data + 0x270, own}) {
            const auto put = [&](UP at, int v) { *reinterpret_cast<volatile int*>(a + at) = v; }; put(4, 0); put(8, 0);
            for (int i = 0; i < 16; ++i) put(0x9C + UP(i) * 4, i == 1 ? weapon : i < 6 ? PC::kUnarmed : -1); for (int i = 0; i < 4; ++i) put(0xDC + UP(i) * 4, kBare[i]);
            for (int i = 0; i < PC::kTalismanSlots; ++i) put(PC::kTalismanOff + UP(i) * 4, -1); put(0x11C, -1); put(0x120, -1);
        }
        for (const UP at : {0x6B8, 0x6A4}) *reinterpret_cast<volatile float*>(chr + at) = 1.f; return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Dressed(UP chr, int weapon) noexcept { const UP own = Read<UP>(chr + 0x670); return own && Read<int>(own + 0x9C + 4) == weapon && Read<int>(own + 8) == 0; }
inline UP PartOf_(UP model, int i) noexcept {
    const UP p = Read<UP>(model + 0x28 + UP(i) * 8), vt = p ? Read<UP>(p) - imageBase : 0; if (!p) return 0; for (const UP k : kPartVtables) if (vt == k) return p; return 0;
}
// Everything off but the weapon while it is wanted. True when the weapon's own model is there.
inline bool Uncover(UP chr, bool lit) noexcept {
    __try {
        const UP model = Read<UP>(chr + 0x680); if (!model) return false; bool there{};
        const auto arm = [&](int i) { const UP p = i >= kRight && i < kRightEnd ? PartOf_(model, i) : 0; return p && Read<UP>(p) == imageBase + kArmVtable && Read<UP>(p + 0x10) ? p : 0; };
        const UP first = arm(kRight); const int hangs = first ? Read<int>(first + 0x144, -1) : -1;   // what hangs elsewhere (a sheath) stays off
        for (int i = 0; i < kPartN; ++i) {
            const UP p = PartOf_(model, i), draw = p ? Read<UP>(p + 0x18) : 0; if (!draw || Read<UP>(draw) != imageBase + kDrawVtable) continue; const bool mine = arm(i) && Read<int>(p + 0x144, -1) == hangs, on = mine && lit;
            auto* bits = reinterpret_cast<volatile U8*>(draw + 0x230); if (((*bits & 1) != 0) != on) *bits = U8((*bits & ~1) | (on ? 1 : 0));
            if (mine) { there = true; *reinterpret_cast<volatile U8*>(p + 0x17b) = 1; if (const UP at = Read<UP>(p + 0x170)) *reinterpret_cast<volatile U8*>(at + 0x6c) = 0; }   // it takes its bone's size
        }
        return there;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline void Tell_(const Bearer& b) noexcept {   // the parts as they are, once per copy
    char line[600]{}; int n = 0; const UP model = Read<UP>(b.slot.actor + 0x680);
    for (int i = 0; model && i < kPartN && n < 520; ++i) if (const UP p = Read<UP>(model + 0x28 + UP(i) * 8)) n += sprintf_s(line + n, sizeof line - n, " %d:%llx,%d,%d,%u", i, static_cast<unsigned long long>(Read<UP>(p) - imageBase), Read<int>(p + 0x140), Read<int>(p + 0x144), unsigned(Read<U8>(Read<UP>(p + 0x18) + 0x230)));
    Log("BEAST_KING_ARM_PARTS|head=%d|chr=%p%s", b.head, reinterpret_cast<void*>(b.slot.actor), line);
}
inline void Untouchable(UP chr) noexcept {   // as 残影释放: terrain only, held in place or not
    (void)PC::NoCharacterHit(Kit(), chr); static int ok = -1; if (ok < 0) { ok = 0; for (const auto& g : ::echo_release::kEntries) if (g.rva == ::echo_release::OutOfPlayRva) ok = SN::Same(g.rva, g.bytes.data(), g.bytes.size()) ? 1 : 0; } if (!ok) return;
    __try { const UP ctrl = Read<UP>(chr + 0x60); if (ctrl && Read<UP>(ctrl) == imageBase + PC::kPlayerCtrlVtable && Read<UP>(ctrl + 0x10) == chr && Read<UP>(ctrl + 0x28) && !(Read<U32>(ctrl + 0xF8) & 0x40u)) Fn<void(__fastcall*)(UP, U8)>(::echo_release::OutOfPlayRva)(ctrl, 1); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline void Feed(Bearer& b, bool on) noexcept {   // not fed any more it ends by itself
    if (!on || trailOff) { b.fed = false; return; } static int ok = -1; const auto& g = ::echo_release::kEntries[0]; if (ok < 0) ok = SN::Same(g.rva, g.bytes.data(), g.bytes.size()) ? 1 : 0; if (!ok) return;
    __try {
        const UP act = ::sinner_invasion::TimeAct(b.slot.actor), self = act ? Read<UP>(act + 0x18) : 0; if (!self || Read<UP>(self) != imageBase + kHandlerVtable || Read<UP>(self + 0x18) != b.slot.actor) { trailOff = true; Log("BEAST_KING_ARM_TRAIL|handler=%p", reinterpret_cast<void*>(self)); return; }
        alignas(16) U8 ev[0x40]{}; const UP p = reinterpret_cast<UP>(&b.trail); const U32 type = 96; memcpy(ev, &type, 4); memcpy(ev + 8, &p, 8); ev[0x18] = b.fed ? 0 : 1; b.fed = true; ++b.trails;
        (void)Fn<UP(__fastcall*)(UP, UP, UP, UP)>(::echo_release::EntryARva)(self, reinterpret_cast<UP>(ev), 0, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) { trailOff = true; Log("BEAST_KING_ARM_TRAIL_FAULT"); }
}
// How well the weapon sits: its own points against the line it was laid on.
inline void Fits_(Bearer& b) noexcept {
    Grasp g; AcquireSRWLockExclusive(&body::gate); g = grasps[&b - bearers]; ReleaseSRWLockExclusive(&body::gate); static U32 said{}; if (!(g.size > 0) || ++said > 60) return;
    const V a{g.grip.x, g.grip.y, g.grip.z}, line = Sub({g.tip.x, g.tip.y, g.tip.z}, a), way = Norm(line); float along[3]{-1, -1, -1}, off[3]{-1, -1, -1}; const int points[3] = {20, 10100, 10300};
    for (int i = 0; i < 3; ++i) { Position p{}, r{}; if (!PC::DmyPose(b.slot.actor, points[i], p, r)) continue; const V d = Sub({p.x, p.y, p.z}, a); along[i] = Dot(d, way); off[i] = Len(Sub(d, Mul(way, along[i]))); }
    Log("BEAST_KING_ARM_FIT|head=%d|size=%.2f|reach=%.2f|hand=%.2f,%.2f|blade=%.2f,%.2f|trail=%.2f,%.2f|posed=%u|missed=%u|fed=%u", b.head, double(g.size), double(Len(line)), double(along[0]), double(off[0]), double(along[1]), double(off[1]), double(along[2]), double(off[2]), g.posed, g.missed, b.trails);
}
inline constexpr Ms NewbornMs = 2500, SoundMs = 5000, AgainMs = 30000;                    // so long without health is dead; so long alive and the next one is a first try again; after three tries only teeth for so long
enum class Jaw : U8 { Teeth, Steel };                                                     // what this head can strike with
// One side head of a merged beast, every frame. who: its player on this machine; trails: the stroke itself, full: the moment it strikes
inline Jaw Arm(Id owner, int stage, int head, Id id, UP who, UP beast, float size, bool lit, bool trails, bool full, UP world, Ms now) noexcept {
    Bearer* at = BearerOf(owner, head, true); if (!at || !who) return Jaw::Teeth; if (at->id != id) { if (at->id) { Drop(*at, world, "other"); return Jaw::Teeth; } at->id = id; }
    Bearer& b = *at; b.wantedAt = now;
    if (!b.lookAt || now - b.lookAt >= 500) {
        b.lookAt = now; const Holding h = InHand(who); if (h.weapon != b.hold.weapon || h.source != b.hold.source) { b.hold = h; b.dressed = false; Log("BEAST_KING_ARM|owner=%llx|head=%d|weapon=%d|source=%d|tip=%.2f|size=%.2f", owner, head, h.weapon, h.source, double(h.steel.tip), double(h.steel.size)); }
        else if (b.dressed && b.slot.actor && !Dressed(b.slot.actor, h.weapon)) { b.dressed = false; static U32 said{}; if (++said <= 20) Log("BEAST_KING_ARM_AGAIN|head=%d", head); }
    }
    if (!b.hold.steel.Fits()) { if (b.slot.actor) Drop(b, world, "teeth", true); return Jaw::Teeth; }
    const float yaw = Heading(beast); const Position feet = SN::CurrentPoint(beast); if (!SN::Finite(feet) || !std::isfinite(yaw)) return Jaw::Teeth;
    const float ahead = 3.23f * size; const Position place{feet.x + std::sin(yaw) * ahead, feet.y, feet.z + std::cos(yaw) * ahead, 1.f};
    if (!b.slot.actor) {
        if (b.tries >= 3) { if (now < b.tryAt + AgainMs) return Jaw::Teeth; b.tries = 0; } if (now < b.tryAt) return Jaw::Steel; b.tryAt = now + 1500; ++b.tries;
        const U32 map = ::blind_sword::Map(); const bool ok = PC::Spawn(Kit(), b.slot, world, who, id, true, true, map, place, SN::Yaw(beast), GetTickCount64()); if (!ok) return Jaw::Steel; b.dressed = b.up = b.told = b.late = b.lived = false; b.bornAt = now; body::Float(b.slot.actor, true);
        AcquireSRWLockExclusive(&body::gate); grasps[at - bearers] = Grasp{}; ReleaseSRWLockExclusive(&body::gate);
    }
    const UP chr = b.slot.actor; const auto r = SN::ReadActor(world, chr); const Ms age = now - b.bornAt; if (r.valid && r.hp) b.lived = true;
    const bool dead = PC::Dead(r) && (b.lived || age > NewbornMs);                           // without health from the start: it may only not have been given any yet
    if (!r.valid || r.identity.handle != b.slot.handle || dead) {
        static U32 said{}; if (++said <= 60) Log("BEAST_KING_ARM_GONE|head=%d|valid=%u|hp=%u/%u|lived=%u|age_ms=%u|tries=%d", head, unsigned(r.valid), r.hp, r.maximumHp, unsigned(b.lived), unsigned(age), b.tries);
        if (b.lived && age > SoundMs) b.tries = 0; Drop(b, world, r.valid ? "dead" : "lost", true); return Jaw::Steel;
    }
    body::EveryFrame(chr, now);
    if (r.aiKnown && r.aiEnabled) (void)SN::Ai(r.identity, false); Untouchable(chr); const PC::Kit k = Kit();
    if (!b.dressed) { if (b.up) { SN::ApplyHere(chr, k.hideSp); b.up = false; } b.dressed = Dress(chr, b.hold.weapon); b.dressAt = now; }
    if (SN::WarpTo(r.identity, place, Position{0, SN::Yaw(beast), 0, 0}, true)) (void)SN::Place(chr, place);
    const bool there = Uncover(chr, lit && b.up);
    AcquireSRWLockExclusive(&body::gate); Grasp& g = grasps[at - bearers]; if (g.chr != chr || g.handle != b.slot.handle) { g = Grasp{}; g.chr = chr; g.handle = b.slot.handle; } g.behavior = r.identity.behavior; g.beast = beast; g.stage = stage; g.head = head; g.steel = b.hold.steel; const U32 posed = g.posed; ReleaseSRWLockExclusive(&body::gate);
    if (b.dressed && !b.up && there && posed >= 3 && now - b.dressAt >= 700) {
        (void)SN::RemoveEffect(chr, k.hideSp); b.up = true; Position p{}, q{}; b.trail.dmy = PC::DmyPose(chr, 10300, p, q) ? 10300 : 10100;
        Log("BEAST_KING_ARM_UP|head=%d|chr=%p|weapon=%d|ms=%u|posed=%u|trail=%d", head, reinterpret_cast<void*>(chr), b.hold.weapon, unsigned(now - b.dressAt), posed, b.trail.dmy); if (!b.told) { b.told = true; Tell_(b); }
    }
    if (!b.up && !b.late && now - b.dressAt > 2500) { b.late = true; Log("BEAST_KING_ARM_LATE|head=%d|chr=%p|weapon=%d|model=%u|posed=%u|dressed=%u|faults=%u", head, reinterpret_cast<void*>(chr), b.hold.weapon, unsigned(there), posed, unsigned(Dressed(chr, b.hold.weapon)), armFaults); Tell_(b); }
    Feed(b, trails && b.up); if (full && b.up) Fits_(b); return Jaw::Steel;
}
inline int SourceOf(Id owner, int head) noexcept { const Bearer* b = BearerOf(owner, head, false); return b ? b->hold.source : PC::kSourceNone; }
inline void Disarm(UP world, const char* why) noexcept { for (auto& b : bearers) if (b.owner || b.slot.actor) Drop(b, world, why); }
}   // namespace king
