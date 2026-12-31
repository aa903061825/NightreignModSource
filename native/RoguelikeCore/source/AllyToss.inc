// 深渊投技, the game side (rules and maths: AllyToss.h). Included by BeastRide.inc inside namespace beast_ride, after BeastKingPlay.inc.
//   Offer    this machine's Tracker holds the node (1267020) and its hook has brought a downed teammate in: 1267021 on it for as long as the throw may begin, 1267022 while the
//            teammate is still on its way. c0000.hks takes the heavy attack from there (state WylderToss); no throw, no 1267021, the heavy attack as ever
//   Clock    a318_500050 as each machine's own copy of the Tracker plays it. Whoever sees that clip begin knows the throw; the word of the Tracker's machine (channel 29) says who
//            it is, where it comes down and how long it flies, and stands in for the clip on a machine that does not play it
//   Ally     placed on every frame on every machine, as in the beast's mouth: no pushing, no falling, nobody can take hold of it, its seconds stand still. Blows still reach it, so
//   Blade    the pose is laid out in the EndFrame, where the Tracker's own arm is known: the chest is on the sword on that very frame. After the pose DLL has fitted skins
//            to both, what is left between the chest and the sword is taken up once more

//            The rescue on the ally's own machine (carry::GnawBy), once for each throw the Tracker's machine says has come down (Settle), whatever was seen of it here
//   Stabs    a part of the rescue is due as the sword goes in, on the ally's own machine as it sees it; what it did not see of them is made up for as it comes down
//   Splash   whoever else lies within the blast is rescued as well, by less than the ally (SplashGauge): each by its own machine, from where it shows the ally coming down (Settle). No reward, no flight
//   Hint     what Abyss needs to tell the ally on the sword to press (EldenNR_AllyTossMashV1)
//   Back     not up after the blast: the ally's own machine knows (Settle) and says so (Answer); on every machine it is flung back in front of the Tracker, and its seconds stand still a while longer
//   Mash     on the ally's own machine: each attack key it presses while it hangs on the sword is a small rescue
//   Keep     on the Tracker's machine: the clip does not walk it over an edge
//            looked after it all the way round, and the clip's own turn (T224, 240 degrees a second) chased it, which turned it further
namespace toss {
namespace fx = ::relic_sys::hawk;
inline constexpr U32 kNode = 1267020u, kReady = 1267021u, kComing = 1267022u, kBlast = 700000880u, kFx = 1269900u, kPractice = 521040010u, kHeal = 1267023u, kMight = 1267024u;   // kPractice: the rescue target of the training ground
enum Fx : U32 { FxPin, FxCharge, FxStab, FxLift, FxLet, FxFly, FxLand, FxStep = 10, FxWind };
enum class Spot_ : U8 { Under_, Guard, Between };                                                 // on the ground under the ally, at the sword's guard, on the ground between the Tracker's feet
struct Cue_ { float s; U32 fx; Spot_ at; }; inline constexpr Cue_ Cues[] = {{PinS, FxPin, Spot_::Under_}, {25.f / ClipHz, FxCharge, Spot_::Under_}, {70.f / ClipHz, FxStab, Spot_::Under_}, {99.f / ClipHz, FxLift, Spot_::Under_}, {135.f / ClipHz, FxWind, Spot_::Guard}, {139.f / ClipHz, FxCharge, Spot_::Between}};
inline constexpr carry::Tone kSlam[2] = {{5, 440634}, {5, 440070}};

// ---- the pose, under body::gate
struct Pin {
    UP lord{}, lordBody{}, ally{}, body{}; std::uint64_t lordId{}, allyId{}; bool on{}, blade{}, have{}, put{}; Ms at{};
    float sec{}, w{}, spin{}, yaw{}, size{1}, lordSize{1}, back{}, mix{}; V chest{};              // back, mix: of the second table, flung back. spin: added to the heading of the table; without the blade: at chest, facing as if the Tracker faced yaw
    U32 wrote{}, kept{}, missed{}; float gap{}; Bone native[pose::Bones], last[pose::Bones], out[pose::Bones];
};
inline Pin pins[4]{}; inline U32 layFaults{}; inline bool layOff{};
inline V Point_(const Position& p) noexcept { return {p.x, p.y, p.z}; }
inline bool Goal(const Pin& x, UP world, V& at, float& yaw) noexcept {                              // where the chest is to be, and the heading the table goes by
    if (x.blade && x.lord && SN::Resolve(world, x.lordId) == x.lord) if (const Bone* q = body::PoseOf(x.lord, x.lordBody)) {
        const Position p = SN::CurrentPoint(x.lord); const float to = Heading(x.lord); if (SN::Finite(p) && std::isfinite(to)) { at = Add(Point_(p), Out(Mul(BladeAt(q, AlongAt(x.sec)), x.lordSize), to)); yaw = to; return true; }
    }
    at = x.chest; yaw = x.yaw; return true;
}
inline bool Within(const Pin& x, const V& world, float& yaw, V& own) noexcept {                    // a point of the world in the ally's own space, as it stands on the screen now
    const Position p = SN::CurrentPoint(x.ally); yaw = Heading(x.ally); if (!SN::Finite(p) || !std::isfinite(yaw)) return false;
    own = Mul(carry::Own(Sub(world, Point_(p)), yaw), 1 / x.size); return Len(own) < 60;
}
inline void Before(Pin& x) noexcept {
    x.put = false; const UP world = SN::World(); if (!world || SN::Resolve(world, x.allyId) != x.ally || Clock() - x.at > 400) { x.ally = 0; x.have = false; return; }
    Bone* p = body::PoseOf(x.ally, x.body); if (!p) { ++x.missed; x.have = false; if (!x.on) x.ally = 0; return; }
    const bool same = x.have && !memcmp(p, x.last, sizeof x.last);                                   // the engine skipped this character's animation this frame
    if (same) ++x.kept; else if (pose::Sane(p)) memcpy(x.native, p, sizeof x.native); else { ++x.missed; x.have = false; return; }
    V at{}; float yaw{}, mine{}; toss::Want w{};
    if (!x.on || x.w <= 0 || !Goal(x, world, at, yaw) || !Within(x, at, mine, w.chest)) { if (same) memcpy(p, x.native, sizeof x.native); x.have = false; if (!x.on) x.ally = 0; return; }
    w.sec = x.sec; w.w = x.w; w.back = x.back; w.mix = x.mix; w.turn = std::remainder(yaw + x.spin - mine, 2 * kPi); toss::Compose(x.native, w, x.out); memcpy(p, x.out, sizeof x.out); x.put = true; ++x.wrote;
}
inline void After(Pin& x) noexcept {
    if (!x.put || SN::Resolve(SN::World(),x.allyId) != x.ally) return; Bone* p = body::PoseOf(x.ally, x.body); x.have = p != nullptr; if (!p) return;
    V at{}, own{}; float yaw{}, mine{};
    if (const float k = Ramp(x.w, .6f, 1); k > 0 && Goal(x, SN::World(), at, yaw) && Within(x, at, mine, own)) {
        const V d = Sub(own, ChestAt(p)); const float m = Len(d); if (x.w >= 1) x.gap = std::max(x.gap, m * x.size); if (m > .004f && m < .8f) { p[0].t[0] += d.x * k; p[0].t[1] += d.y * k; p[0].t[2] += d.z * k; }
    }
    memcpy(x.last, p, sizeof x.last);
}
inline void Lay(bool after) noexcept {
    if (layOff) return; __try { for (auto& x : pins) if (x.ally) { if (after) After(x); else Before(x); } }
    __except (EXCEPTION_EXECUTE_HANDLER) { for (auto& x : pins) x.ally = 0; if (++layFaults >= 3) layOff = true; }
}
struct Sits { float sec{}, w{}, spin{}, yaw{}; bool blade{}; V chest{}; float back{}, mix{}; };
inline void Show(const SN::Identity& lord, const SN::Identity& ally, const Sits& s_, float lordSize, float size, Ms now) noexcept {
    AcquireSRWLockExclusive(&body::gate); Pin* at{}; for (auto& x : pins) if (x.ally == ally.actor && x.allyId == ally.handle) at = &x;
    if (!at) for (auto& x : pins) if (!x.ally) { at = &x; x.have = x.put = false; x.wrote = x.kept = x.missed = 0; x.gap = 0; break; }
    if (at) { Pin& x = *at; x.lord = lord.actor; x.lordId = lord.handle; x.lordBody = lord.behavior; x.ally = ally.actor; x.allyId = ally.handle; x.body = ally.behavior; x.on = true; x.at = now; x.blade = s_.blade; x.sec = s_.sec; x.w = s_.w; x.spin = s_.spin; x.yaw = s_.yaw; x.chest = s_.chest; x.back = s_.back; x.mix = s_.mix; x.size = size; x.lordSize = lordSize; }
    ReleaseSRWLockExclusive(&body::gate);
}
struct Tally { U32 wrote{}, kept{}, missed{}; float gap{}; };
inline Tally Hide(UP ally) noexcept { Tally t{}; AcquireSRWLockExclusive(&body::gate); for (auto& x : pins) if (ally && x.ally == ally) { t = {x.wrote, x.kept, x.missed, x.gap}; x.on = false; x.at = Clock(); } ReleaseSRWLockExclusive(&body::gate); return t; }

// ---- one throw as this machine shows it
enum class Act : U8 { None, Held, Air, Down, Back, Watch };                                              // Watch: it lies there on its own, and its machine sees to it that it does not fall out of the world
struct Guard {
    Position lordWas{}, allyWas{}, sample{}, pending{}, reserve{};
    ground::Reason reason{ground::Clear};
    float distance{-1}, room{};
    Ms next{}, retry{}, wait{}, keepAt{};
    unsigned bad{};
    bool placed{}, finished{}, up{}, backTouch{}, firm{}, halted{}, backup{}, ground{};   // ground: the ray saw a floor where the ally would be put back, as the throw began
};
struct Toss {
    Guard guard{};
    Act act{}; UP ally{}; std::uint64_t allyId{}; Id who{}; U32 serial{}; bool lead{}, sawClip{}, own{}, off{}, risen{}, aimed{}, known{}, quiet{};   // lead: thrown by this player; own: the ally is this machine's; off: nothing hits it
    Position from{}, start{}, goal{}, stood{}, last{}, safe{}; float fromYaw{}, turnFrom{}, turnTo{}, spin{}, yaw{}, sec{}, w{}, size{1}, lordSize{1}, slide{1}; V chest{}, spot{}, rest{}; bool steps{}, back{};             // back: rest is a place to be flung back to
    Flight fly{}; Over_ hop{}; float hopW{}, air{}; Mash mash{}; Position firm{}; bool edge{}, loose{}; float viewAt{}, viewed{}, facedAt{}, faced{}; U8 kind{}, stabs{}; Ms began{}, seenAt{}, letAt{}, downAt{}, backAt{}, settle{}, grace{};   // air: the ground it was let go over; firm: the Tracker's last place with ground ahead of it; viewed, faced: how far the camera and the Tracker went round while it was held, for the log
    UP tail{}; U32 cues{}, frames{}, warps{}, saved{};
};
// The game's lock manager, updated in 0x757d20: +0x2830 locked, +0x2832 the game's own "let go", set in six places of its (0xc0db44 is one) and obeyed at 0x757f57 before anything else:
// the camera stays where it looks, no other target is taken. The player +0xD1 locked, +0x768 onto whom (0x759345). Only marking the one on the sword as not lockable would hand the lock
// on to the next enemy where the player has that option on.
inline constexpr UP kLockManRva = 0x3c13c48, kLetGo = 0x2832, kLockedOn = 0x768;
inline constexpr NativeGuard kLetGoGuards[] = {{0xc0db44, 19, {0x48,0x8b,0x05,0xfd,0x60,0x00,0x03,0x48,0x85,0xc0,0x74,0x07,0xc6,0x80,0x32,0x28,0x00,0x00,0x01}},
    {0x757f57, 17, {0x41,0x38,0x9f,0x32,0x28,0x00,0x00,0x74,0x0c,0x66,0x41,0x89,0x9f,0x31,0x28,0x00,0x00}}, {0x759345, 7, {0x48,0x89,0x8b,0x68,0x07,0x00,0x00}}};
inline int letGoOk = -1;
inline bool LockedOnto(UP chr, std::uint64_t who) noexcept { return body::Locked(chr) && Read<std::uint64_t>(chr + kLockedOn, ~0ull) == who; }
inline bool LetGo() noexcept {
    if (letGoOk < 0) { const UP bad = FirstBad(kLetGoGuards); letGoOk = bad ? 0 : 1; Log("ALLY_TOSS_LOCK|ok=%d|guard=%llx", letGoOk, static_cast<unsigned long long>(bad)); }
    if (!letGoOk) return false;
    __try { const UP man = Read<UP>(imageBase + kLockManRva); if (!man) return false; *reinterpret_cast<volatile U8*>(man + kLetGo) = 1; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { letGoOk = 0; Log("ALLY_TOSS_LOCK_FAULT"); return false; }
}
struct Due { U32 serial{}; Ms at{}, from{}, down{}; bool other{}; };                                 // a throw that came down with this player: heard at, begun, landed. other: with somebody else, while this player lay there too
struct Track { Ms interrupted{}; Id id{}; UP lord{}; std::uint64_t lordId{}; Clip clip{}; UP prey{}; std::uint64_t preyId{}; Ms preyAt{}; bool holds{}; U32 done{}; Due due[2]{}; Told told{}; Toss x{}; U32 flung{}, answered{}, stabFor{}; U8 stabs{}; };   // one Tracker. stabFor, stabs: the last throw that rescued this player as the sword went in, and which of the times. prey: the downed one its hook held last; done, paid: the last throw of its word that was begun here; due: what came down with this player and is not settled; flung: the throw whose ally is not up and flies back; answered: the last one its ally said so of (it says it several times)
inline Track tracks[1 + 6]{};                                                                      // [0] this player
inline struct { U32 serial{}; Word w{}; bool dirty{}, node{}; Ms sentAt{}, overAt{}, nodeAt{}, readyAt{}, comingAt{}; bool ready{}, coming{}; Ms upAt{}, paidAt{}; Answer answer{}; Ms answerAt{}, answerSent{}, prizeAt{}, prizeWas{}, stabAt[Stabs]{}; } my{};
struct Past { Id id{}; U32 serial{}, paid{}; }; inline Past past[8]{}; inline int pastAt{};        // of each player, through leaving and coming back: the last throw heard of, and the last one settled here
struct Sight { bool on{}; Damped p{}; float w{}, away{}; std::int64_t was{}; }; inline Sight sight{};   // View
namespace hint { struct View { U32 size{}, shown{}, pressed{}, most{}; }; inline std::atomic<U32> now{}; inline std::atomic<Ms> at{}; }   // for Abyss: 1 << 16 on the sword and still down, | the presses that counted
inline Past& Of(Id id) noexcept { for (auto& p : past) if (p.id == id) return p; Past& p = past[pastAt]; pastAt = (pastAt + 1) % 8; p = {id, 0, 0}; return p; }
inline bool Alive(const Track& t, UP world) noexcept { return t.lord && world && SN::Resolve(world, t.lordId) == t.lord; }   // before anything of it is read: a player who left is freed memory

inline bool Busy(const Toss& x) noexcept { return x.act == Act::Held || x.act == Act::Air || x.act == Act::Down || x.act == Act::Back; }
inline bool Holds(UP chr) noexcept { for (const auto& t : tracks) if (chr && t.x.ally == chr && Busy(t.x)) return true; return false; }
inline bool Mouthed(UP chr) noexcept { const auto in = [&](const carry::Haul& h) { return h.ally == chr && !h.landed && !h.slipped; }; if (in(s.haul)) return true; for (const auto& m : s.mates) if (in(m.haul)) return true; return false; }
inline bool MateChr(UP chr) noexcept { for (const auto& m : s.mates) if (m.id && chr && Here(m) == chr) return true; return false; }
inline bool Fits(UP chr) noexcept { return chr && chr != s.beast && carry::Downed(chr) && (chr == s.me || MateChr(chr) || Read<U32>(chr + 0x68) == kPractice); }
inline float SizeOf(UP chr) noexcept {                                                             // two points of the body that hang on its root: 1.0284 m apart on a character of size 1
    Position a{}, b{}; if (!carry::Point(chr, 95, a) || !carry::Point(chr, 291, b)) return 1; const float k = Dist(a, b) / 1.0284f; return k > .5f && k < 2.f ? k : 1.f;
}
inline int Ray(const V& a, const V& b, float& f, V& n) noexcept {                                  // as carry::Probe, but the map alone: to that one the arm of a boss is ground and wall too (native/nr-terrain-ray-layers.md)
    if (!::undertaker_blink::Abi()) return -1; const UP root = Read<UP>(imageBase + 0x3c1e028); if (!root || !Read<UP>(root + 0x98)) return -1;
    alignas(16) Position from{a.x, a.y, a.z, 1.f}, to{b.x, b.y, b.z, 1.f}, up{}; U8 hit{255}; f = -1; using Cast = void*(__fastcall*)(void*, U8*, const Position*, const Position*, U32, float*, Position*);
    __try { if (Fn<Cast>(0xd81490)(nullptr, &hit, &from, &to, safety::kMapOnly, &f, &up) != &hit || hit > 1) return -1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
    n = {up.x, up.y, up.z}; return !hit ? 0 : std::isfinite(f) && f >= 0 && f <= 1 && SN::Finite(up) ? 1 : -1;
}
inline UP Roped(UP world, UP chr) noexcept {                                                       // what this character's grapple holds
    if (!body::hookOn.load(std::memory_order_relaxed)) return 0;
    __try {
        const UP mods = Read<UP>(chr + 0x1b8), rope = mods ? Read<UP>(mods + 0x138) : 0; if (!rope || Read<UP>(rope) != imageBase + body::kRopeVtable || !Read<U8>(rope + 0x70) || !Read<U8>(rope + 0x71)) return 0;
        std::uint64_t end = ~std::uint64_t{}; Fn<void(__fastcall*)(UP, std::uint64_t*)>(body::kRopeEndRva)(rope + 0x78, &end); return SN::Resolve(world, end);
    } __except (EXCEPTION_EXECUTE_HANDLER) { body::hookOn = false; Log("ALLY_TOSS_HOOK_FAULT"); return 0; }
}
inline bool Queue(UP chr, float& at, U32& w) noexcept {                                            // the throw's clip in the character's queue (SinnerInvasion.h AnimQueued), by its whole number
    const UP ta = ::sinner_invasion::TimeAct(chr); w = ta ? Read<U32>(ta + 0xe8, 99) : 99; if (w >= 10) return false;
    for (U32 back = 1; back <= 10; ++back) { const UP e = ta + 0x20 + ((w + 10 - back) % 10) * 0x14; if (Read<U32>(e) == kClip) { at = Read<float>(e + 8); return std::isfinite(at); } } return false;
}
inline void Cue(U32 id, const V& at, float yaw) noexcept { if (const UP me = LocalPlayer()) (void)fx::Once(me, kFx + id, {at.x, at.y, at.z, 1}, yaw + kPi); }   // yaw: the thrower's heading; the effects are made for one that looks along -Z
inline V Floor(const V& p, float else_) noexcept { float f = 1; V up{}; const V top{p.x, p.y + .4f, p.z}; return {p.x, Ray(top, Sub(top, {0, 6, 0}), f, up) > 0 ? top.y - 6 * f : else_, p.z}; }
inline void Slam(UP at) noexcept {
    if (!body::voiceOn) return; const int none = -1;
    __try { for (const auto& tone : kSlam) { UP handle{}; Fn<UP(__fastcall*)(UP*, UP, const carry::Tone*, const int*, U8)>(carry::kSayRva)(&handle, at, &tone, &none, 1); Fn<void(__fastcall*)(UP*)>(carry::kSaidRva)(&handle); } }
    __except (EXCEPTION_EXECUTE_HANDLER) { body::voiceOn = false; Log("ALLY_TOSS_SOUND_FAULT"); }
}
inline bool Blast(UP me, const V& at) noexcept {
    const auto weapon = [&](int source) { return Fn<int(__fastcall*)(UP, int)>(PC::kSourceWeaponRva)(me, source); }; int source = PC::kSourceNone; PC::ShotInfo si{};
    __try { const UP own = Read<UP>(me + 0x670); const int first = own && Read<int>(own) == 2 ? -2 : -1, second = -3 - first; source = weapon(first) > 0 ? first : weapon(second) > 0 ? second : PC::kSourceNone; }   // +0: the grip (0x66b060), 2 = the left weapon in both hands
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    const bool ok = PC::EmitAsPlayer(me, kBlast, {at.x, at.y + .3f, at.z, 1}, {0, SN::Yaw(me), 0, 1}, source, &si);
    Log("ALLY_TOSS_BLAST|ok=%u|bullet=%d|source=%d|weapon=%d|stat=%.2f,%.2f,%.2f,%.2f", unsigned(ok), si.bullet, si.src, si.weapon, double(si.stat[0]), double(si.stat[1]), double(si.stat[2]), double(si.stat[3])); return ok;
}
inline V Cm(const std::int16_t (&v)[3]) noexcept { return {v[0] / 100.f, v[1] / 100.f, v[2] / 100.f}; }
inline void Cm(const V& d, std::int16_t (&v)[3]) noexcept { const float a[3] = {d.x, d.y, d.z}; for (int i = 0; i < 3; ++i) v[i] = std::int16_t(std::lround(std::clamp(a[i], -300.f, 300.f) * 100)); }
inline void Heed(Toss& x, const Word& w, const Position& stood) noexcept { const V o = Point_(stood); x.spot = Add(o, Cm(w.at)); x.fly.s = w.fly / 1000.f; x.kind = w.kind; x.back = w.back != 0; x.rest = Add(o, Cm(w.rest)); x.known = true; }   // where the Tracker's machine says it goes
inline void Tail(UP& h, const V& at, float yaw) noexcept {
    if (!h) { if (const UP me = LocalPlayer()) h = fx::Show(me, kFx + FxFly, {at.x, at.y, at.z, 1}, -std::sin(yaw), -std::cos(yaw)); }
    if (h) { fx::Pose q{}; q.pos = {at.x, at.y, at.z, 1}; q.yaw = yaw + kPi; (void)fx::Place(h, kFx + FxFly, q); }
}
inline void Say(Phase p, const Toss& x, float yaw, Ms now) noexcept {
    if (!x.who || x.who == s.self) return; Word w{}; w.who = x.who; w.serial = x.serial; w.phase = U8(p); w.kind = x.kind; w.ms = std::uint16_t(std::clamp(p == Phase::Over ? LetS + x.fly.s : x.sec, 0.f, 60.f) * 1000); w.face = PackFace(yaw);
    if (Aimed(w)) { Cm(Sub(x.spot, Point_(x.stood)), w.at); w.fly = std::uint16_t(std::lround(x.fly.s * 1000)); w.back = x.back; if (x.back) Cm(Sub(x.rest, Point_(x.stood)), w.rest); }
    my.w = w; my.dirty = true; if (p == Phase::Over || p == Phase::Cut) my.overAt = now;
}
#include "AllyTossSafety.inc"
// Its own again: at the end, or because something is gone.
inline void Free(Toss& x, UP world, const char* why) noexcept {
    if (!x.ally) { x = Toss{}; return; } const bool same = world && SN::Resolve(world, x.allyId) == x.ally, busy = Busy(x);
    if (x.lead && !x.quiet && (x.act == Act::Held || x.act == Act::Air)) Say(Phase::Cut, x, x.yaw, Clock());
    if (x.tail) { if (world) fx::Drop(x.tail, true); x.tail = 0; }                                  // it is this player's own effect, whoever is gone
    if (busy && same && std::strcmp(why,"transfer")) Emergency(x,world,why);
    if (busy) { if (same) { (void)body::NoPush(x.ally, false); if (x.off) (void)HitOff(x.ally, false); } body::Mark(x.ally, false); }
    const Tally t = Hide(x.ally); if (busy || std::strcmp(why, "done")) Log("ALLY_TOSS_END|ally=%p|why=%s|act=%u|sec=%.2f|frames=%u|placed=%u|posed=%u/%u/%u|gap_cm=%.1f", reinterpret_cast<void*>(x.ally), why, unsigned(x.act), double(x.sec), x.frames, x.warps, t.wrote, t.kept, t.missed, double(t.gap * 100));
    x = Toss{};
}
inline void Prize(Ms now) noexcept { if (my.prizeWas && now - my.prizeWas < 3000) return; my.prizeWas = now; my.prizeAt = now + 300; }   // it got up on this throw: its due, once, as soon as it stands
inline void Prizes(const SN::Reading& me, Ms now) noexcept {
    if (!my.prizeAt || now < my.prizeAt) return; const U8 down = Read<U8>(s.me + carry::kDownState); if (down && now < my.prizeAt + 2500) return; my.prizeAt = 0; if (down == 1 || !me.hp) return;
    SN::ApplyHere(s.me, kHeal); SN::ApplyHere(s.me, kMight); Log("ALLY_TOSS_REWARD|state=%u|hp=%u/%u|might=%u", down, me.hp, me.maximumHp, unsigned(SN::HasEffect(s.me, kMight)));
}
inline void Land(Toss& x, const SN::Reading& r, Ms now) noexcept {
    Position feet{};
    if (!ReleaseHere(x,r,now,feet)) return;
    auto& g = x.guard;
    g.sample = feet; g.next = now + 150; g.bad = 0; g.finished = false; g.up = !carry::Downed(x.ally);
    if (x.own && x.ally == s.me && !x.quiet && !carry::Downed(x.ally)) Prize(now); if (!x.quiet && carry::Downed(x.ally)) x.grace = now + GraceMs;
    (void)body::NoPush(x.ally, false); if (x.off) (void)HitOff(x.ally, false); x.off = false; body::Mark(x.ally, false); const Tally t = Hide(x.ally); x.safe = feet; x.settle = now + (x.own ? 4000 : WatchMs); x.act = Act::Watch; if (x.tail) fx::Drop(x.tail, true);
    Log("ALLY_TOSS_DOWN|ally=%p|flung=%u|risen=%u|state=%u|frames=%u|placed=%u|posed=%u/%u/%u|gap_cm=%.1f|saved=%u|clear_m=%.3f|changed=%u|why=%s|verified=%u", reinterpret_cast<void*>(x.ally), unsigned(x.backAt != 0), unsigned(x.risen), unsigned(Read<U8>(x.ally + carry::kDownState)), x.frames, x.warps, t.wrote, t.kept, t.missed, double(t.gap * 100), x.saved, double(g.distance), unsigned(g.reason != ground::Clear), ground::Why(g.reason), unsigned(g.distance >= 0));
}
inline bool Begin(Track& t, UP world, UP ally, Id who, U32 serial, bool lead, Ms now) noexcept {
    if (!Alive(t,world) || !ally || SN::Resolve(world,Read<std::uint64_t>(ally+8)) != ally) return false;
    const auto r = SN::ReadActor(world, ally); const float yaw = Heading(t.lord), face = Heading(ally); if (!r.valid || !r.identity.behavior || !std::isfinite(yaw) || !std::isfinite(face)) return false;
    for (auto& o : tracks) if (&o != &t && o.x.ally == ally) { if (Busy(o.x) && o.id < t.id) { Log("ALLY_TOSS_RIVAL|ally=%p|by=%llx", reinterpret_cast<void*>(ally), o.id); return false; } Free(o.x, world, "rival"); }   // two on one ally: the lower id has it, on every machine
    Free(t.x, world, "again"); (void)body::Hook(); Toss& x = t.x; x.act = Act::Held; x.began = now; x.ally = ally; x.allyId = r.identity.handle; x.who = who; x.serial = serial; x.lead = lead; x.own = ally == s.me || (lead && !MateChr(ally));
    x.guard.allyWas = x.from = x.last = SN::CurrentPoint(ally); x.fromYaw = face; x.guard.lordWas = x.start = x.goal = SN::CurrentPoint(t.lord); x.turnFrom = x.turnTo = yaw; x.size = SizeOf(ally); x.lordSize = SizeOf(t.lord); body::Mark(ally, true);
    x.yaw = yaw; x.spin = std::remainder(face - yaw - LayAt(t.clip.on ? t.clip.t : 0.f), 2 * kPi);
    const V chest = Add(Point_(x.from), Out(Down(ChestDown, x.size), face)); float step = 0; x.chest = chest;
    if (lead && SN::Finite(x.start)) {                                                               // it turns to the ally and takes the step that brings the sword's point over the chest
        const V pin = Out(Down(PinAt, x.lordSize), 0); x.turnTo = std::atan2(chest.x - x.start.x, chest.z - x.start.z) - std::atan2(pin.x, pin.z); const V at = Out(Down(PinAt, x.lordSize), x.turnTo);
        V d{chest.x - at.x - x.start.x, 0, chest.z - at.z - x.start.z}; const float m = Len(d), ahead = d.x * std::sin(x.turnTo) + d.z * std::cos(x.turnTo), most = ahead < 0 ? BackM : LungeM; if (m > most) d = Mul(d, most / m); step = Len(d);
        if (step > .05f) {
            const V begin = Point_(x.start);
            for (float k = step; k >= .05f; k -= .16f) {
                const V point = Add(begin,Mul(d,k/step));
                V goal = point, normal{};
                if (ground::FloorAt(Ray,goal,normal,1.f,StepM) != ground::Clear ||
                    !StepClear(begin,goal,x.lordSize)) continue;
                x.steps = true; x.goal = FeetAt(goal,0); step = k; break;
            }
        }
    }
    if (lead) {
        const auto home = ground::Test(Ray,Point_(x.start),Point_(x.start),x.lordSize);
        if (home.ok) { x.guard.firm = true; x.firm = FeetAt(home.p,0); x.guard.room = home.distance; }
    }
    if (x.own) {
        const V home = Anchor(x);
        const auto prior = ground::Find(Ray,home,home,x.size);
        if (prior.ok) { x.guard.backup = true; x.guard.reserve = FeetAt(prior.p,0); }
    }
    {
        V home = Point_(HomeOf(x)), normal{};
        x.guard.ground = ground::Surface(Ray,home,normal) == ground::Clear;
    }
    Log("ALLY_TOSS_BEGIN|by=%llx|ally=%p|who=%llx|lead=%u|own=%u|serial=%u|clip=%.2f|m=%.2f|up=%.2f|step=%.2f|steps=%u|size=%.3f/%.3f|gauge=%.0f|pose=%u", t.id, reinterpret_cast<void*>(ally), who, unsigned(lead), unsigned(x.own), serial, double(t.clip.t), double(Flat({chest.x, 0, chest.z, 1}, x.start)), double(chest.y - x.start.y), double(step), unsigned(x.steps), double(x.lordSize), double(x.size), double(Read<float>(ally + carry::kGauge)), unsigned(body::poseOn));
    x.sec = t.clip.on ? std::max(0.f, t.clip.t) : !lead && serial && t.told.Live(now) ? float(now - t.told.at) / 1000.f : 0.f;
    x.seenAt = now; x.began = now - std::min(now, Ms(1000.f * x.sec));   // seenAt: the blend onto the sword starts where this machine does
    if (lead) Say(Phase::Hold, x, yaw, now); return true;
}
inline void Shift(Toss& x, const V& d) noexcept {                                                  // the origin moved under us
    for (Position* p : {&x.from, &x.start, &x.goal, &x.stood, &x.last, &x.safe, &x.firm, &x.guard.pending, &x.guard.sample, &x.guard.lordWas, &x.guard.allyWas, &x.guard.reserve}) { p->x += d.x; p->y += d.y; p->z += d.z; } for (V* p : {&x.chest, &x.spot, &x.rest, &x.fly.from, &x.fly.to, &x.hop.from, &x.hop.fall, &x.hop.rest}) *p = Add(*p, d); x.hop.floor += d.y; x.air += d.y;
    if (x.ally == s.me) sight.p.at = Add(sight.p.at, d);
}
// The ally for the next frame: its own point under (or beside) where its chest will be.
inline void Put(Toss& x, const SN::Identity& ally, const V& chest, float yaw, float w, float low, Ms now, const float (&down)[3] = ChestDown) noexcept {
    const V off = Out(Down(down, x.size), yaw); Position at{chest.x - off.x, std::max(chest.y - off.y, low), chest.z - off.z, 1.f}; if (w < 1) at = Mix(x.from, at, w);
    x.guard.placed = SN::WarpTo(ally, at, Position{0, Flip(yaw), 0, 0}, true);
    if (x.guard.placed) ++x.warps; ++x.frames; x.last = at; (void)body::NoPush(x.ally, true); (void)body::NoGrab(x.ally); body::Mark(x.ally, true); body::EveryFrame(x.ally, now);
    const bool lies = carry::Downed(x.ally); if (lies && !(Read<float>(x.ally + carry::kPause) >= 1.f)) { (void)SN::SetValue(x.ally + carry::kPause, std::bit_cast<U32>(1.f)); ++x.saved; }
    if (!lies && !x.off) { x.off = HitOff(x.ally, true); x.risen = true; Log("ALLY_TOSS_RISEN|ally=%p|sec=%.2f|off=%u", reinterpret_cast<void*>(x.ally), double(x.sec), unsigned(x.off)); }   // somebody got it up on the way: it is on nobody's sword to be hit
    if (x.ally == s.me) { body::mutes[0] = 0xffffffffu; body::muted[0] = s.me; }
}
// Where it goes, on the Tracker's machine: toward the lock, or straight ahead.
inline void Aims(Track& t, UP world, Ms now) noexcept {
    Toss& x = t.x; const Position feet = x.stood; float yaw = Heading(t.lord), want = WithoutM; const bool locked = body::Locked(t.lord) && !LockedOnto(t.lord, x.allyId);
    if (locked) if (const Position goal = Read<Position>(t.lord + 0xE0); SN::Finite(goal) && Flat(goal, feet) < 200) { want = std::clamp(Flat(goal, feet), LeastM, MostM); if (Flat(goal, feet) > .3f) yaw += std::clamp(std::remainder(std::atan2(goal.x - feet.x, goal.z - feet.z) - yaw, 2 * kPi), -1.6f, 1.6f); }
    carry::Foe foes[carry::kFoes]{}; carry::Body bodies[carry::kFoes]; const int n = carry::Bodies(world, foes, carry::Foes(world, 0, feet, MostM + 10, foes), bodies);
    const Blow b = Aim(Point_(feet), yaw, want, x.lordSize, bodies, n, Ray,x.size); if (b.kind == Wall || b.kind == Feet) MarkChange(x,ground::Across); x.spot = b.at; x.kind = b.kind; x.fly.s = b.s; x.known = true; x.turnFrom = Heading(t.lord); x.turnTo = yaw;
    const Spot r = Rest(Point_(feet), yaw, WalkAt(EndS) - WalkAt(x.sec), b.at, x.size, bodies, n, Ray); x.back = r.any; x.rest = r.at; Say(Phase::Fly, x, yaw, now);
    Log("ALLY_TOSS_AIM|locked=%u|want=%.1f|m=%.1f|kind=%u|up=%.2f|s=%.3f|turn=%.0f|foes=%d|sec=%.3f|back=%u|rest=%.1f,%.2f|view=%.0f|faced=%.0f", unsigned(locked), double(want), double(b.metres), b.kind, double(b.at.y - feet.y), double(b.s), double(std::remainder(yaw - Heading(t.lord), 2 * kPi) * 57.2958f), n, double(x.sec), unsigned(r.any), double(r.any ? Flat({r.at.x, 0, r.at.z, 1}, feet) : 0), double(r.any ? r.at.y - feet.y : 0), double(x.viewed * 57.2958f), double(x.faced * 57.2958f));
}
inline void Leave(Track& t, UP world, Ms now, bool quiet, const char* why) noexcept {
    Toss& x = t.x;
    if (!world || !x.ally || SN::Resolve(world,x.allyId) != x.ally) { Free(x,world,"ally_gone"); return; }
    const bool here = Alive(t, world); if (here) if (const float yaw = Heading(t.lord); std::isfinite(yaw)) x.yaw = yaw;
    if (x.lead && quiet) Say(Phase::Cut, x, x.yaw, now); if (x.tail) fx::Drop(x.tail, true); x.act = Act::Air; x.quiet = quiet; x.air = here ? SN::CurrentPoint(t.lord).y : x.from.y;
    if (quiet) {
        x.spot = Floor(x.chest,x.from.y);
        CorrectChest(x,x.spot,Stand(ChestDown,x.size,x.yaw + LayAt(x.sec) + x.spin * SpinAt(x.sec)));
        const V low = x.spot; x.letAt = now; x.fly = Throw(x.chest, {low.x, low.y + ChestDown[1] * x.size, low.z}, QuietS); }
    else {
        if (!x.known) { const Position feet = x.aimed ? x.stood : here ? SN::CurrentPoint(t.lord) : x.goal; const Blow b = Aim(Point_(feet), x.yaw, WithoutM, x.lordSize, nullptr, 0, Ray,x.size); if (b.kind == Wall || b.kind == Feet) MarkChange(x,ground::Across); x.spot = b.at; x.fly.s = b.s; }   // the word is not here yet: as without a lock, and put right when it comes
        CheckImpact(x);
        x.letAt = now - Ms(std::clamp(x.sec - LetS, 0.f, .1f) * 1000); x.fly = Throw(x.chest, Add(x.spot, {0, LieM, 0}), x.fly.s); Cue(FxLet, x.chest, x.yaw);
    }
    Log("ALLY_TOSS_FLY|ally=%p|why=%s|known=%u|sec=%.3f|from_up=%.2f|m=%.2f|s=%.3f|gauge=%.0f", reinterpret_cast<void*>(x.ally), why, unsigned(x.known), double(x.sec), double(x.chest.y - x.spot.y), double(Len(Sub(x.fly.to, x.fly.from))), double(x.fly.s), double(Read<float>(x.ally + carry::kGauge)));
}
inline bool Lies(UP chr) noexcept { return carry::Downed(chr) && Read<float>(chr + carry::kGauge) > 0; }
inline bool Flies(const Track& t) noexcept { return t.flung && t.flung == t.x.serial && t.x.back && !t.x.quiet; }
// Not up: back in front of the Tracker, from where it is now (pressed into the ground for a moment; on a machine that heard of it late it has begun to slide, or lies there already).
inline void Back_(Track& t, const Position& at, Ms now) noexcept {
    Toss& x = t.x; t.flung = 0; x.hopW = x.w;
    if (x.act == Act::Watch) { x.hopW = 0; x.risen = false; const float face = Heading(x.ally); if (SN::Finite(at) && std::isfinite(face)) x.chest = Add(Point_(at), Out(Down(LoopDown, x.size), face)); body::Mark(x.ally, true); }
    x.backAt = std::max(now, x.downAt + Ms(StillS * 1000)); CheckBack(x); x.guard.backTouch = false; x.act = Act::Back;
    Log("ALLY_TOSS_BACK|ally=%p|late_ms=%u|m=%.2f|up=%.2f|s=%.2f|gauge=%.1f|seconds=%.1f", reinterpret_cast<void*>(x.ally), unsigned(now - x.downAt), double(Len(Sub({x.rest.x, 0, x.rest.z}, {x.chest.x, 0, x.chest.z}))), double(x.rest.y - x.spot.y), double(x.hop.s), double(Read<float>(x.ally + carry::kGauge)), double(Read<float>(x.ally + carry::kSecondsLeft)));
}
inline void Strike(Track& t, UP world) noexcept {
    Toss& x = t.x; CheckImpact(x); x.act = Act::Down; x.sec = LandS; x.chest = Add(x.spot, {0, Slide[0][1], 0}); x.downAt = x.letAt + Ms(x.fly.s * 1000); if (x.tail) fx::Drop(x.tail, true); Cue(FxLand, x.spot, x.yaw); Slam(x.ally); const UP lord = Alive(t, world) ? t.lord : 0;
    if (x.lead) Say(lord && Blast(lord, x.spot) ? Phase::Over : Phase::Cut, x, x.yaw, Clock()); const float before = Read<float>(x.ally + carry::kGauge); if (x.lead && x.own && lord) { carry::GnawBy(x.ally, lord, LandGauge + StabGauge * float(Unpaid(x.stabs))); if (Lies(x.ally)) t.flung = x.serial; }   // the practice target; a teammate: Settle
    // it slides on for half a metre: not into a wall, not over an edge
    const V go = Out({Slide[SlideN - 1][0], 0, Slide[SlideN - 1][2]}, x.yaw), a = Add(x.spot, {0, .4f, 0}), b = Add(a, Mul(go, 1 + BodyM / std::max(.1f, Len(go)))); float f = 1; V up{}; x.slide = Ray(a, b, f, up) > 0 && up.y < .5f ? 0.f : Ray(b, Sub(b, {0, 1.2f, 0}), f, up) == 0 ? 0.f : 1.f;
    if (x.slide > 0) {
        const V start = Add(x.spot,Stand(ChestDown,x.size,x.yaw+LayEnd));
        const auto skid = ground::Test(Ray,start,Add(start,go),x.size);
        if (!skid.ok || skid.changed) { x.slide = 0; MarkChange(x,skid.why); }
        // SlideAt is a curved track, with its largest forward bend in the first
        // tenth of a second. Check the inside of the bend as well as the end.
        if (x.slide > 0) {
            const V p = SlideAt(.082f);
            const auto bend = ground::Test(Ray,start,Add(start,Out({p.x,0,p.z},x.yaw)),x.size);
            if (!bend.ok || bend.changed) { x.slide = 0; MarkChange(x,bend.why); }
        }
    }
    Log("ALLY_TOSS_STRIKE|ally=%p|lead=%u|own=%u|down=%u|gauge=%.1f->%.1f|slide=%.0f", reinterpret_cast<void*>(x.ally), unsigned(x.lead), unsigned(x.own), unsigned(carry::Downed(x.ally)), double(before), double(Read<float>(x.ally + carry::kGauge)), double(x.slide));
}
inline void Run(Track& t, UP world, Ms now) noexcept {
    Toss& x = t.x;
    if (!world || !x.ally || SN::Resolve(world,x.allyId) != x.ally) { Free(x,world,"ally_gone"); return; }
    const auto ally = SN::ReadActor(world, x.ally); if (!ally.valid || ally.identity.handle != x.allyId || !ally.identity.behavior) { Free(x, world, "ally_gone"); return; }
    if (x.lead && x.who && !x.quiet && (x.act == Act::Held || x.act == Act::Air) && now >= my.sentAt + SayMs) { const float ms = (x.act == Act::Held ? x.sec : LetS + (now > x.letAt ? float(now - x.letAt) / 1000.f : 0.f)) * 1000; my.w.ms = std::uint16_t(std::clamp(ms, 0.f, 60000.f)); my.dirty = true; }   // said again and again while it lasts
    if (!x.lead && x.serial && t.told.any && t.told.w.serial == x.serial && t.told.w.phase == U8(Phase::Cut) && !x.quiet && (x.act == Act::Held || x.act == Act::Air)) Leave(t, world, now, true, "told");
    if (x.act == Act::Held && now - x.began > 9000) Leave(t, world, now, true, "long");
    const auto lord = Alive(t,world) ? SN::ReadActor(world,t.lord) : SN::Reading{};
    auto& g = x.guard;
    const V da = Sub(Point_(ally.point),Point_(g.placed && x.act != Act::Watch ? x.last : g.allyWas));
    const V dl = lord.valid ? Sub(Point_(lord.point),Point_(g.lordWas)) : V{};
    const float jump = x.own && x.act != Act::Watch ? 4.f : 14.f;
    if (lord.valid && Len(da) > jump && Len(dl) > jump && Len(Sub(da,dl)) < 1.5f) {
        Shift(x,dl);
        Log("ALLY_TOSS_ORIGIN|ally=%.2f|lord=%.2f|error=%.2f",double(Len(da)),double(Len(dl)),double(Len(Sub(da,dl))));
    } else if (Len(da) > jump || (Len(dl) > jump && Busy(x))) {
        // The game moved only one actor. The destination belongs to the new map.
        const bool moved = Len(da) > jump;
        Log("ALLY_TOSS_TRANSFER|ally=%.2f|lord=%.2f|act=%u",double(Len(da)),double(Len(dl)),unsigned(x.act));
        t.clip.spent = true; t.flung = 0; t.interrupted = now;
        if (x.serial) t.done = x.serial;
        if (!moved && Busy(x)) Emergency(x,world,"lord_transfer");
        if (moved && x.own && Busy(x)) {
            const auto dest = ground::Find(Ray,Point_(ally.point),Point_(ally.point),x.size);
            if (dest.ok && dest.changed) (void)PlaceFeet(x,ally,FeetAt(dest.p));
            Log("ALLY_TOSS_DOWN|ally=%p|clear_m=%.3f|changed=%u|why=transfer|verified=%u",reinterpret_cast<void*>(x.ally),double(dest.ok ? dest.distance : -1.f),unsigned(dest.changed),unsigned(dest.ok));
        }
        Free(x,world,"transfer"); return;
    }
    g.allyWas = ally.point;
    if (lord.valid) g.lordWas = lord.point;
    if (g.retry) {
        if (now >= g.retry) { x.last = g.pending; g.placed = false; Land(x,ally,now); }
        else if (g.placed) (void)PlaceFeet(x,ally,x.last);
        return;
    }
    if (x.act == Act::Watch) {
        if (x.own && !g.up && !carry::Downed(x.ally)) { g.up = true; x.settle = now + 4000; }
        Recover(x,ally,now);
        if (Flies(t) && now - x.downAt < LateMs && carry::Downed(x.ally)) Back_(t, ally.point, now);
        else {
            if (now < x.grace && carry::Downed(x.ally)) if (const float left = float(x.grace - now) / 1000.f; !(Read<float>(x.ally + carry::kPause) >= left - .05f)) { (void)SN::SetValue(x.ally + carry::kPause, std::bit_cast<U32>(left)); ++x.saved; }
            if (now >= std::max(x.settle, x.grace) && (!x.own || g.finished || g.up || now - x.began > 120000)) Free(x, world, "done"); return;
        }
    }
    Sits sits{};
    if (x.act == Act::Held) {
        const bool here = lord.valid && lord.identity.behavior, told = !x.lead && t.told.Live(now) && t.told.w.serial == x.serial; x.sawClip |= t.clip.on;
        // If a visible clip stopped right before release, allow one transport interval for its Cut.
        // A machine without any clip continues to use message milliseconds throughout.
        const bool pending = !t.clip.on && x.sawClip && told && now - t.clip.movedAt <= 100 + SayMs && t.told.w.ms < 1000.f * LetS;
        const float sec = t.clip.on ? t.clip.t : pending ? x.sec : told ? float(now - t.told.at) / 1000.f : -1.f;
        if (!here || sec < 0 || (x.lead && (!lord.hp || carry::Downed(t.lord)))) {
            // A throw starts at LetS only. A lost clip before that drops the ally quietly, even during the last turn.
            Leave(t, world, now, true, here ? "cut" : "lord_gone");
        }
        else {
            x.sec = sec; const float yaw = Heading(t.lord); if (std::isfinite(yaw)) x.yaw = yaw; body::EveryFrame(t.lord, now);
            if (x.lead && sec < LungeS) {
                alignas(16) Position face{0, Flip(x.turnFrom + std::remainder(x.turnTo - x.turnFrom, 2 * kPi) * Ramp(sec, 0, JoinS)), 0, 0};
                if (x.steps) (void)SN::WarpTo(lord.identity, Mix(x.start, x.goal, Ramp(sec, 0, LungeS)), face, true); else Fn<void(__fastcall*)(UP, const Position*)>(kFaceRva)(t.lord, &face);
            }
            if (sec < PinS) x.spin = std::remainder(x.fromYaw - x.yaw - LayAt(sec), 2 * kPi);          // as it lies
            if (!x.aimed && sec >= AimS) { x.aimed = true; x.stood = lord.point; if (x.lead) Aims(t, world, now); }
            if (x.lead && x.aimed && sec < HoldEndS) { alignas(16) Position face{0, Flip(x.turnFrom + std::remainder(x.turnTo - x.turnFrom, 2 * kPi) * Ramp(sec, AimS, TurnEndS)), 0, 0}; Fn<void(__fastcall*)(UP, const Position*)>(kFaceRva)(t.lord, &face); }
            if (!x.known && x.aimed && told && Aimed(t.told.w)) Heed(x, t.told.w, x.stood);
            if (x.own && x.serial && carry::Downed(x.ally)) for (int i = 0; i < Stabs; ++i) if (sec >= StabS[i] && !(x.stabs >> i & 1)) {   // the sword goes in
                x.stabs |= U8(1 << i); t.stabFor = x.serial; t.stabs = x.stabs; const bool twice = my.stabAt[i] && now - my.stabAt[i] < 1500; const float before = Read<float>(x.ally + carry::kGauge);   // twice: two Trackers on one ally
                if (!twice) { my.stabAt[i] = now; carry::GnawBy(x.ally, t.lord, StabGauge); } Log("ALLY_TOSS_STAB|n=%d|sec=%.2f|twice=%u|gauge=%.1f->%.1f", i + 1, double(sec), unsigned(twice), double(before), double(Read<float>(x.ally + carry::kGauge)));
            }
            if (x.own && x.ally == s.me && sec < LetS && carry::Downed(s.me)) {                       // it strikes for itself
                bool keys[4]{}; for (int k = 0; k < 4; ++k) keys[k] = beast_ride::Held(s.me, k) > 0;
                if (const int more = x.mash.Press(keys)) { const float before = Read<float>(s.me + carry::kGauge); carry::GnawBy(s.me, t.lord, MashGauge * float(more)); Log("ALLY_TOSS_MASH|n=%d|sec=%.2f|gauge=%.1f->%.1f", x.mash.n, double(sec), double(before), double(Read<float>(s.me + carry::kGauge))); }
                if (sec >= PinS && Lies(s.me)) { hint::now = 1u << 16 | U32(x.mash.n); hint::at = now; }
            }
            Pin now_{}; now_.lord = t.lord; now_.lordId = t.lordId; now_.lordBody = lord.identity.behavior; now_.blade = true; now_.sec = sec; now_.lordSize = x.lordSize; now_.yaw = x.yaw; now_.chest = x.frames ? x.chest : Add(Point_(x.from), Out(Down(ChestDown, x.size), x.fromYaw)); float to{}; (void)Goal(now_, world, x.chest, to);
            if (sec >= LetS) Leave(t, world, now, false, "let");
            else {
                const float w = std::min(Grip(sec), Ramp(float(now - x.seenAt) / 1000.f, 0, JoinS)), spin = LayAt(sec) + x.spin * SpinAt(sec); x.w = w; sits = {sec, w, x.spin * SpinAt(sec), x.yaw, true, x.chest}; Show(lord.identity, ally.identity, sits, x.lordSize, x.size, now); Put(x, ally.identity, x.chest, x.yaw + spin, w, std::min(x.from.y, lord.point.y) - .1f, now);
                for (U32 i = 0; i < std::size(Cues); ++i) if (const Cue_& c = Cues[i]; sec >= c.s && !(x.cues >> i & 1)) {
                    x.cues |= 1u << i; if (sec >= c.s + .24f) continue; V at = c.at == Spot_::Under_ ? x.chest : Point_(lord.point);
                    if (c.at != Spot_::Under_) if (const Bone* q = body::PoseOf(t.lord, lord.identity.behavior)) at = Add(at, Out(Mul(c.at == Spot_::Guard ? BoneAt(q, kWeapon).t : Mul(Add(BoneAt(q, Feet_[0]).t, BoneAt(q, Feet_[1]).t), .5f), x.lordSize), x.yaw));
                    Cue(c.fx, c.at == Spot_::Guard ? at : Floor(at, lord.point.y), x.yaw);
                }
                return;
            }
        }
    }
    // Only the carried ally is protected against grabs (Put).
    if (x.act == Act::Air) {
        float since = now > x.letAt ? float(now - x.letAt) / 1000.f : 0.f;
        if (!x.quiet && !x.known && t.told.Live(now) && t.told.w.serial == x.serial && Aimed(t.told.w)) {   // the word came after it had left
            const Word& w = t.told.w; const V at = At(x.fly, since); Heed(x, w, x.aimed ? x.stood : lord.valid ? lord.point : x.last); CheckImpact(x); x.fly = Throw(at, Add(x.spot, {0, LieM, 0}), std::max(.1f, w.fly / 1000.f - since)); x.letAt = now; since = 0;
        }
        {
            x.chest = At(x.fly, since); const float u = std::min(1.f, since / x.fly.s), yaw = x.yaw + LayEnd;
            if (x.quiet) { sits = {x.sec, x.w * (1 - Ramp(u, 0, 1)), x.spin * SpinAt(x.sec), x.yaw, false, x.chest}; Show(lord.identity, ally.identity, sits, x.lordSize, x.size, now); Put(x, ally.identity, x.chest, x.yaw + LayAt(x.sec) + x.spin * SpinAt(x.sec), x.w, std::min(x.spot.y, x.from.y), now); if (u >= 1) Land(x, ally, now); return; }
            if (since < x.fly.s) { x.sec = LetS + (LandS - LetS) * u; x.w = std::max(x.w, Ramp(float(now - x.seenAt) / 1000.f, 0, JoinS)); sits = {x.sec, x.w, 0, x.yaw, false, x.chest}; Show(lord.identity, ally.identity, sits, x.lordSize, x.size, now); Put(x, ally.identity, x.chest, yaw, x.w, std::min(x.spot.y, x.fly.from.y - 3), now); Tail(x.tail, x.chest, x.yaw); return; }
            Strike(t, world);
        }
    }
    if (x.act == Act::Down && Flies(t)) Back_(t, ally.point, now);
    if (x.act == Act::Down) {
        const float u = now > x.downAt ? float(now - x.downAt) / 1000.f : 0.f; const V on = SlideAt(u); x.chest = Add(x.spot, Out({on.x * x.slide, on.y, on.z * x.slide}, x.yaw)); x.sec = LandS + u; const float w = Fades(u, x.risen || !carry::Downed(x.ally));
        const V off = Out(Down(ChestDown, x.size), x.yaw + LayEnd); const Position feet{x.chest.x - off.x, x.spot.y + .02f, x.chest.z - off.z, 1.f}; sits = {x.sec, w, 0, x.yaw, false, x.chest}; Show(lord.identity, ally.identity, sits, x.lordSize, x.size, now); Put(x, ally.identity, {x.chest.x, feet.y + off.y, x.chest.z}, x.yaw + LayEnd, 1, feet.y, now);
        if (w <= 0) Land(x, ally, now);
    }
    if (x.act == Act::Back) {
        const float at = now >= x.backAt ? float(now - x.backAt) / 1000.f : -float(x.backAt - now) / 1000.f, down = at - x.hop.s, w = std::max(x.hopW, Ramp(at, 0, .12f)) * BackFades(down, x.risen || !carry::Downed(x.ally)), turn = BackTurn(x.hop, at);
        if (down >= 0 && !g.backTouch) {
            g.backTouch = true;
            const V offset = Stand(LoopDown,x.size,x.yaw+LayBack);
            CorrectChest(x,x.rest,offset);
            const V delta = Sub(x.rest,x.hop.rest);
            x.hop.rest = x.rest; x.hop.fall = Add(x.hop.fall,delta);
            const auto skid = ground::Test(Ray,Anchor(x),Add(x.hop.fall,offset),x.size);
            if (!skid.ok || skid.changed) { x.hop.fall = x.rest; MarkChange(x,skid.why); }
        }
        x.chest = BackAt(x.hop, at); const V off = Out(Down(LoopDown, x.size), x.yaw + turn); const float u = std::clamp(at / x.hop.s, 0.f, 1.f), low = x.hop.floor + (x.hop.rest.y - x.hop.floor) * u + .02f; const Position feet{x.chest.x - off.x, x.hop.rest.y + .02f, x.chest.z - off.z, 1.f};
        sits = {x.sec, w, 0, x.yaw, false, x.chest, RowAt(x.hop, at), at < 0 ? 0.f : x.sec < LandS + .03f ? 1.f : Ramp(at, 0, .1f)}; Show(lord.identity, ally.identity, sits, x.lordSize, x.size, now);
        Put(x, ally.identity, down >= 0 ? V{x.chest.x, feet.y + off.y, x.chest.z} : x.chest, x.yaw + turn, 1, down >= 0 ? feet.y : low, now, LoopDown);
        if (at >= 0 && u < .45f) Tail(x.tail, x.chest, x.yaw); else if (x.tail) fx::Drop(x.tail, true);
        if (down >= 0 && !(x.cues >> 30 & 1)) { x.cues |= 1u << 30; Cue(FxStep, x.hop.fall, x.yaw); }
        if (w <= 0 && down > 0) Land(x, ally, now);
    }
}
// The clip carries the Tracker a good metre forward: not past an edge. It stays at its last place with ground ahead of it, and does the rest there.
inline void Keep(Track& t, UP world) noexcept {
    Toss& x = t.x; if (!x.lead || !x.ally || x.quiet || !t.clip.on || t.clip.t < LungeS || t.clip.t > 3.24f || !Alive(t, world)) return; const auto lord = SN::ReadActor(world, t.lord); const float yaw = Heading(t.lord); if (!lord.valid || !SN::Finite(lord.point) || !std::isfinite(yaw)) return;
    const V at = Point_(lord.point);
    auto& g = x.guard;
    const Ms now = Clock();
    if (g.firm && Dist(lord.point,x.firm) > 3.f) return;
    bool under = true;
    if (!g.halted) {
        // Reuse the previous clearance only for small movements within its margin.
        if (g.firm && Flat(lord.point,x.firm) < std::clamp(g.room - ground::Radius(x.lordSize) - .04f,0.f,.20f)
            && std::fabs(lord.point.y-x.firm.y) < .035f && now < g.keepAt) return;
        const auto test = ground::Test(Ray,Point_(g.firm ? x.firm : x.start),at,x.lordSize);
        float ahead{};
        under = test.ok && test.p.y <= at.y+.04f && at.y-test.p.y < .35f;
        if (under && Under(Ray,Add(at,{std::sin(yaw)*AheadM,0,std::cos(yaw)*AheadM}),1,StepM,ahead)) {
            g.firm = true; x.firm = FeetAt(test.p,0); g.room = test.distance; g.keepAt = now+300;
            // Empty air has no lateral hit. Cache a step only if the floor
            // extends beyond it too, including around the sides of the foot.
            const float margin = ground::Radius(x.lordSize)+.24f;
            for (int i=0;i<16;i+=2) {
                V rim = Add(test.p,Mul(ground::ring[i],margin)), normal{};
                const V next = Add(test.p,Mul(ground::ring[(i+2)%16],margin));
                if (ground::FloorAt(Ray,rim,normal,.46f,.46f) != ground::Clear ||
                    !ground::Open(Ray,ground::Up(rim,.8f),ground::Up(next,.8f)) ||
                    !ground::Open(Ray,ground::Up(rim,.05f),ground::Up(rim,ground::Height(x.lordSize)))) {
                    g.room=0; break;
                }
            }
            if (g.room > ground::Radius(x.lordSize)+.075f) return;
        }
        g.halted = true; g.keepAt = 0;
    }
    if (!g.firm && now < g.keepAt) return;
    if (!g.firm || now >= g.keepAt) {
        const V ref = Point_(g.firm ? x.firm : x.start);
        const auto valid = ground::Find(Ray,ref,ref,x.lordSize);
        g.keepAt = now+250;
        if (!valid.ok) { g.firm = false; return; }
        x.firm = FeetAt(valid.p,0); g.firm = true;
    } else if (Dist(lord.point,x.firm) > .001f) {
        V floor = Point_(x.firm), normal{};
        if (ground::Surface(Ray,floor,normal) != ground::Clear || std::fabs(floor.y-x.firm.y) > .03f) {
            g.keepAt = 0; return;
        }
    }
    alignas(16) Position face{0, Flip(x.aimed && t.clip.t < HoldEndS ? x.turnFrom + std::remainder(x.turnTo - x.turnFrom, 2 * kPi) * Ramp(t.clip.t, AimS, TurnEndS) : yaw), 0, 0}; const bool ok = SN::WarpTo(lord.identity, {x.firm.x, x.firm.y, x.firm.z, 1.f}, face, true);
    if (!x.edge) { x.edge = true; Log("ALLY_TOSS_EDGE|sec=%.2f|under=%u|held=%u", double(t.clip.t), unsigned(under), unsigned(ok)); }
}
inline void Loose() noexcept {
    for (auto& t : tracks) {
        Toss& x = t.x; const bool hung = x.ally == s.me; if (!x.ally || !(x.lead || hung) || (x.act != Act::Held && x.act != Act::Air && x.act != Act::Back)) continue;
        if (x.lead && body::lockOn.load(std::memory_order_relaxed)) __try { Fn<void(__fastcall*)(UP)>(body::kNoLockRva)(x.ally + body::kLockPoints); } __except (EXCEPTION_EXECUTE_HANDLER) { body::lockOn = false; Log("ALLY_TOSS_LOCK_FAULT"); }   // nor locked onto again
        if (hung ? body::Locked(s.me) : LockedOnto(s.me, x.allyId)) { const bool asked = LetGo(); if (!x.loose) { x.loose = true; Log("ALLY_TOSS_LOOSE|hung=%u|asked=%u|sec=%.2f", unsigned(hung), unsigned(asked), double(x.sec)); } }   // the Tracker's lock on an enemy stays: that is where it throws
        if (x.lead && x.act == Act::Held) { float v{}; const float f = Heading(s.me); if (CameraYaw(SN::CurrentPoint(s.me), v) && std::isfinite(v) && std::isfinite(f)) { if (x.frames > 1) { x.viewed += std::fabs(std::remainder(v - x.viewAt, 2 * kPi)); x.faced += std::fabs(std::remainder(f - x.facedAt, 2 * kPi)); } x.viewAt = v; x.facedAt = f; } }
    }
}
// The cameras of the two, on their own machines.
inline void Calm() noexcept { sight = Sight{}; eye.w = 0; ::quest::jiahao::cam::other = 0.f; }
inline void View(UP world, Ms now) noexcept {
    static LARGE_INTEGER f{}; if (!f.QuadPart) QueryPerformanceFrequency(&f); LARGE_INTEGER c{}; QueryPerformanceCounter(&c); const float dt = sight.was ? std::clamp(float(double(c.QuadPart - sight.was) / double(f.QuadPart)), 0.f, .1f) : 0.f; sight.was = c.QuadPart;
    Track* in{}; for (auto& t : tracks) if (Busy(t.x) && (t.x.lead || t.x.ally == s.me)) in = &t;
    const bool out = in && !in->x.quiet && now - in->x.began < Ms(PullTillS * 1000) && (!in->x.lead || in->clip.on); sight.away = std::clamp(sight.away + (out ? dt / PullInS : -dt / PullOutS), 0.f, 1.f); ::quest::jiahao::cam::other = PullM * Ramp(sight.away, 0, 1);
    if (in && in->x.ally == s.me && in->x.frames && cam.hooked) {
        Toss& x = in->x; V to = Point_(x.last); float k = HeldK; if (!sight.on || sight.w < 1) { if (!sight.on || sight.w <= 0) sight.p = {Point_(x.frames < 3 ? x.from : SN::CurrentPoint(s.me)), {}}; sight.on = true; sight.w = 1; }
        if (x.act == Act::Held) { if (Alive(*in, world)) if (const Position p = SN::CurrentPoint(in->lord); SN::Finite(p)) to = Point_(p); }
        else if (x.act == Act::Air) { k = FlungK; const float u = std::clamp(x.fly.s > 0 && now > x.letAt ? float(now - x.letAt) / 1000.f / x.fly.s : 0.f, 0.f, 1.f); to = {x.chest.x, x.air + (x.spot.y - x.air) * u, x.chest.z}; }
        else if (x.act == Act::Back) { k = BackK; const float b = Ramp(now > x.backAt ? float(now - x.backAt) / 1000.f : 0.f, 0, BackBlendS); const V own = Stand(LoopDown, x.size, x.yaw + LayBack), at = Add(x.rest, {own.x, 0, own.z}); to = Add(Mul(V{x.chest.x, x.spot.y, x.chest.z}, 1 - b), Mul(at, b)); }
        else k = FlungK;
        sight.p.Step(to, k, dt);
    } else if (sight.on) { if (const Position p = SN::CurrentPoint(s.me); SN::Finite(p)) sight.p.Step(Point_(p), HeldK, dt); sight.w -= dt / .4f; if (sight.w <= 0) { sight.on = false; sight.w = 0; } }   // back on its own point
    eye.x = sight.p.at.x; eye.y = sight.p.at.y; eye.z = sight.p.at.z; eye.w = sight.on ? Ramp(sight.w, 0, 1) : 0.f;
}
inline void Mark_(U32 id, bool on, bool& is, Ms& at, Ms now) noexcept {                            // the two rows the script reads: 0.3 s each, on this player alone
    if (on) { if (!is || now - at >= 120) { SN::ApplyHere(s.me, id); at = now; } } else if (is) (void)SN::RemoveEffect(s.me, id); is = on;
}
inline void Offer(const SN::Reading& me, UP world, Ms now) noexcept {
    if (now - my.nodeAt >= 250) { my.nodeAt = now; const bool node = SN::HasEffect(s.me, kNode); if (node != my.node) { my.node = node; Log("ALLY_TOSS_NODE|on=%u|hook=%u", unsigned(node), unsigned(body::hookOn.load())); } }
    const Track& t = tracks[0]; bool near_ = false, coming = false; float m = 0, up = 0;
    if (my.node && !layOff && !s.beast && me.hp && s.rider.kind == Kind::None && !s.rig.chr && !t.clip.on && !Busy(t.x) && t.prey && now - t.preyAt <= HookMs && SN::Resolve(world, t.preyId) == t.prey && Fits(t.prey) && t.prey != s.me && !Holds(t.prey) && !Mouthed(t.prey)) {
        const Position p = SN::CurrentPoint(t.prey); const float face = Heading(t.prey); if (SN::Finite(p) && std::isfinite(face)) { const V chest = Add(Point_(p), Out(Down(ChestDown, 1), face)); m = Flat({chest.x, 0, chest.z, 1}, me.point); up = chest.y - me.point.y; near_ = m <= (t.holds ? 3.2f : NearM) && std::fabs(up) <= NearUpM; coming = !near_ && t.holds; }
    }
    if (t.x.act == Act::Held && t.x.sec < .8f) coming = true;                                         // the throw has somebody: without this c0000.hks gives the clip up after .3 s
    if (near_ != my.ready || coming != my.coming) { static U32 said{}; if (++said <= 200) Log("ALLY_TOSS_OFFER|ready=%u|coming=%u|m=%.2f|up=%.2f|hooked=%u|since=%u", unsigned(near_), unsigned(coming), double(m), double(up), unsigned(t.holds), unsigned(t.prey ? now - t.preyAt : 0)); }
    Mark_(kReady, near_, my.ready, my.readyAt, now); Mark_(kComing, coming, my.coming, my.comingAt, now);
}
inline void Watch(Track& t, Id id, UP chr, UP world, Ms now) noexcept {
    if (chr && chr == t.lord && !Alive(t,world)) chr = 0;
    const std::uint64_t h = chr ? Read<std::uint64_t>(chr + 8) : 0;
    if (chr && SN::Resolve(world,h) != chr) chr = 0;
    if (t.lord != chr || t.lordId != h) { if (t.x.act == Act::Held) Leave(t, world, now, true, "copy"); t.lord = chr; t.lordId = h; t.clip = Clip{}; t.prey = 0; } t.id = id;
    t.holds = false; if (!chr) return; float at{}; U32 w{}; const bool found = Queue(chr, at, w); t.clip.Read(found, at, w, now);
    if (const UP held = Roped(world, chr); held) { if (Fits(held)) { t.prey = held; t.preyId = Read<std::uint64_t>(held + 8); t.preyAt = now; t.holds = true; } else t.prey = 0; }
}
// Somebody else came down next to this player, who lies there as well. Where: as this machine shows it, so a throw it does not show does nothing.
inline void Splash(const Track& t, const Due& was, bool here, Ms now) noexcept {
    const Word& w = t.told.w; const bool word = t.told.any && w.serial == was.serial && Aimed(w) && t.x.aimed, seen = t.x.act != Act::None && !t.x.quiet && (t.x.serial == was.serial || !t.x.serial) && (word || t.x.known);   // no serial: seen, and this word is the first that got through
    const V spot = word ? Add(Point_(t.x.stood), Cm(w.at)) : t.x.spot; const bool past_ = my.upAt > was.down + 300, down = carry::Downed(s.me); const Position p = SN::CurrentPoint(s.me); const float face = Heading(s.me), before = Read<float>(s.me + carry::kGauge); bool in = false; float m = -1;   // past_: it went down after the blast
    if (seen && SN::Finite(p) && std::isfinite(face)) { const V chest = Add(Point_(p), Out(Down(ChestDown, 1), face)); m = Len(Sub(chest, spot)); in = Caught(spot, Point_(p), chest); }
    if (here && down && in && !past_) carry::GnawBy(s.me, t.lord, SplashGauge);
    Log("ALLY_TOSS_SPLASH|by=%llx|serial=%u|here=%u|seen=%u|down=%u|past=%u|in=%u|m=%.2f|wait_ms=%u|gauge=%.1f->%.1f", t.id, was.serial, unsigned(here), unsigned(seen), unsigned(down), unsigned(past_), unsigned(in), double(m), unsigned(now - was.at), double(before), double(Read<float>(s.me + carry::kGauge)));
}
// The rescue: the Tracker's machine says that the ally came down, so it is given where there was a blow. A cut throw gives none but for the stabs it got to, a stretch of silence loses none, and two Trackers on one ally count once.
inline void Settle(Track& t, UP world, Ms now) noexcept {
    for (Due& d : t.due) {
        if (!d.serial) continue; const bool here = Alive(t, world), showing = t.x.serial == d.serial && !t.x.quiet && (t.x.act == Act::Held || t.x.act == Act::Air); if ((!here || showing) && now - d.at < 1000) continue;   // together with the landing that is seen here
        const Due was = d; d = {}; Past& p = Of(t.id); if (!p.paid || Newer(was.serial, p.paid)) p.paid = was.serial;
        if (was.other) { Splash(t, was, here, now); continue; }
        const bool past_ = my.upAt > was.from + 300, twice = my.paidAt && (was.down > my.paidAt ? was.down - my.paidAt : my.paidAt - was.down) < 1500, down = carry::Downed(s.me);   // past_: it has been up since, this is another fall
        const float before = Read<float>(s.me + carry::kGauge); if (here && !past_ && !twice) {
            carry::GnawBy(s.me, t.lord, LandGauge + StabGauge * float(Unpaid(t.stabFor == was.serial ? t.stabs : U8(0)))); my.paidAt = was.down;
            if (!Lies(s.me)) { if (down && !Busy(t.x)) Prize(now); }                                 // up: its due as it lands (Land), or now if it lies there already
            else if (t.x.serial == was.serial && t.x.back) { t.flung = was.serial; my.answer = {t.id, was.serial}; my.answerAt = now; my.answerSent = 0; }   // not up: it flies back, here and everywhere
        }
        Log("ALLY_TOSS_RESCUE|by=%llx|serial=%u|here=%u|down=%u|past=%u|twice=%u|wait_ms=%u|back=%u|gauge=%.1f->%.1f", t.id, was.serial, unsigned(here), unsigned(down), unsigned(past_), unsigned(twice), unsigned(now - was.at), unsigned(t.flung == was.serial), double(before), double(Read<float>(s.me + carry::kGauge)));
    }
}
inline Id IdOf(UP chr) noexcept { if (chr == s.me) return s.self; for (const auto& m : s.mates) if (m.id && Here(m) == chr) return m.id; return 0; }
inline void Frame(const SN::Reading& me, UP world, Ms now) noexcept {
    Watch(tracks[0], s.self, s.me, world, now);
    for (int i = 0; i < 6; ++i) {                                                                    // the same places as s.mates; another player in one: the old throw is seen to its end first
        const Mate& m = s.mates[i]; Track& t = tracks[i + 1]; if (t.id && t.id != m.id) {
            if (t.x.act == Act::Held) Leave(t, world, now, true, "left"); if (t.x.act != Act::None || t.due[0].serial || t.due[1].serial) { t.lord = 0; t.lordId = 0; t.clip = Clip{}; t.prey = 0; continue; }   // it comes down by itself, and is seen to until it lies safe
            t = Track{};
        }
        if (m.id) Watch(t, m.id, Here(m), world, now);
    }
    if (!carry::Downed(s.me)) my.upAt = now; Offer(me, world, now);
    const auto fit = [&](const Track& t, UP chr, float most) { if (!Fits(chr) || Mouthed(chr)) return false; const Position a = SN::CurrentPoint(chr), b = SN::CurrentPoint(t.lord); return SN::Finite(a) && SN::Finite(b) && Flat(a, b) <= most && std::fabs(a.y - b.y) <= most / 2; };
    const auto hooked = [&](const Track& t) { return t.prey && now - t.preyAt <= HookMs + 1000 && SN::Resolve(world, t.preyId) == t.prey && fit(t, t.prey, FarM); };
    for (auto& t : tracks) if (t.id && Alive(t,world) && !Busy(t.x)) {
        const bool lead = &t == &tracks[0], seen = t.clip.on && !t.clip.spent; const Word& w = t.told.w; const Ms age = now - t.told.at;
        const bool told = !lead && (!t.interrupted || t.told.at > t.interrupted) && t.told.Live(now) && w.serial != t.done && w.serial != t.x.serial && (t.clip.on || (age >= 480 && age < 2320));   // the word alone: only once its clip should long have been seen
        if (!seen && !told) continue; if (t.clip.on && t.clip.t > LetS) { t.clip.spent = true; continue; }   // too late for all of it
        UP ally{}; Id who{}; U32 serial{};
        if (lead) { t.clip.spent = true; if (hooked(t)) { ally = t.prey; who = IdOf(ally); if (!my.serial) my.serial = static_cast<U32>(std::time(nullptr)); if (!++my.serial) ++my.serial; serial = my.serial; } else Log("ALLY_TOSS_EMPTY|prey=%p|since=%u", reinterpret_cast<void*>(t.prey), unsigned(t.prey ? now - t.preyAt : 0)); }
        else if (told) { who = w.who; ally = Carried(who); serial = w.serial; if (!fit(t, ally, 2 * FarM)) continue; }   // its copy may still be on the way here; who is on its feet again is not taken
        else if (t.told.any && now - t.told.heard < StaleMs && w.phase == U8(Phase::Cut)) { t.clip.spent = true; t.done = w.serial; }   // over before it was seen here
        else if (t.clip.t > .08f && hooked(t)) { ally = t.prey; who = IdOf(ally); }                    // no word yet: whom that hook held last. Without a serial until the word is here
        if (ally) { t.clip.spent = true; if (serial && !lead) t.done = serial; (void)Begin(t, world, ally, who, serial, lead, now); }
    }
    for (auto& t : tracks) if (t.x.act != Act::None) {
        if (&t != &tracks[0] && Busy(t.x) && t.x.act != Act::Down && t.x.act != Act::Back && !t.x.quiet && !t.x.serial && t.told.any && now - t.told.heard < StaleMs && t.told.w.serial != t.done) {   // begun by what was seen; now the word is here, and it is right
            if (t.told.w.who != t.x.who) { Log("ALLY_TOSS_OTHER|by=%llx|who=%llx->%llx", t.id, t.x.who, t.told.w.who); Free(t.x, world, "other"); t.clip.spent = false; continue; }
            t.x.serial = t.done = t.told.w.serial;
        }
        Run(t, world, now);
    }
    for (auto& t : tracks) if (&t != &tracks[0]) Settle(t, world, now);
    Keep(tracks[0], world); Loose(); View(world, now); Prizes(me, now);
}
inline void Reset(UP world) noexcept { Calm(); for (auto& t : tracks) { Free(t.x, world, "reset"); t = Track{}; } const auto was = my; my = {}; my.serial = was.serial; if (was.overAt && was.w.phase >= U8(Phase::Over)) { my.w = was.w; my.overAt = was.overAt; my.dirty = was.dirty; my.sentAt = was.sentAt; } }   // how the last one ended is still said
#pragma pack(push, 1)
struct TossMsg { relic_sys::peers::Head h; Word w; }; struct AnswerMsg { relic_sys::peers::Head h; Answer a; };
#pragma pack(pop)
inline bool Take(Id from, const relic_sys::peers::Head& h, const U8* buf, int n, Ms now) noexcept {
    if (n == int(sizeof(AnswerMsg))) {
        AnswerMsg a; memcpy(&a, buf, sizeof a); if (!a.a.lord || !a.a.serial) return false; if (!MateOf(from, true)) return true;
        for (auto& t : tracks) if (t.id == a.a.lord && ((t.x.serial == a.a.serial && t.x.who == from) || (t.told.any && t.told.w.serial == a.a.serial && t.told.w.who == from))) if (t.answered != a.a.serial) { t.answered = a.a.serial; Log("ALLY_TOSS_ANSWER|by=%llx|lord=%llx|serial=%u|act=%u", from, a.a.lord, a.a.serial, unsigned(t.x.act)); t.flung = a.a.serial; }
        return true;
    }
    if (n != int(sizeof(TossMsg))) return false; TossMsg m; memcpy(&m, buf, sizeof m); if (!Valid(m.w)) return false;
    if (const Mate* x = MateOf(from, true)) { Track& t = tracks[1 + (x - s.mates)]; if (t.id != from) { if (t.id) return true; t.id = from; } Past& p = Of(from); if (!t.told.any) t.told.floor = p.serial;
        t.told.Take(m.w, h.seq, now); if (t.told.any) p.serial = t.told.w.serial;
        const bool other = m.w.who != s.self; if (m.w.phase == U8(Phase::Over) && (!other || carry::Downed(s.me)) && m.w.serial != t.due[0].serial && m.w.serial != t.due[1].serial && (!p.paid || Newer(m.w.serial, p.paid))) {   // kept apart: the next throw's word may be here in the same moment
            const Ms begun = t.told.any && t.told.w.serial == m.w.serial ? t.told.at : now > m.w.ms ? now - m.w.ms : 0; Due& d = t.due[0].serial ? t.due[1] : t.due[0]; if (!d.serial) d = {m.w.serial, now, begun, begun + m.w.ms, other};
        }
    } return true;
}
inline void Speak(const sinner_invasion::coop::PartyV1& p, Ms now) noexcept {
    if (my.answer.serial && now - my.answerAt < 500 && now - my.answerSent >= 120) { AnswerMsg a{}; a.h = relic_sys::peers::Make(static_cast<relic_sys::peers::Type>(29), p, ++s.seq); a.a = my.answer; relic_sys::peers::SendAll(p, &a, sizeof a); my.answerSent = now; }
    if (!my.w.serial || !(my.dirty || (my.overAt && now - my.overAt < 600 && now - my.sentAt >= 50))) return;
    TossMsg m{}; m.h = relic_sys::peers::Make(static_cast<relic_sys::peers::Type>(29), p, ++s.seq); m.w = my.w; relic_sys::peers::SendAll(p, &m, sizeof m); my.dirty = false; my.sentAt = now;
}
// Abyss, once a frame on its own thread: 1 = this player hangs on the sword and a press may still count.
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_AllyTossMashV1(hint::View* out) noexcept {
    if (!out || out->size != sizeof(hint::View)) return 0; const Ms at = hint::at.load(), now = Clock(); const U32 v = hint::now.load(); out->shown = at && now - at < 250; out->pressed = v & 0xffff; out->most = U32(MashMost); return out->shown;
}
#ifdef NATIVE_SELFTEST
inline int Fixtures() noexcept {
    { hint::View v{}; if (EldenNR_AllyTossMashV1(&v)) return 98; v.size = sizeof v; const Ms was = hint::at; hint::at = 0; if (EldenNR_AllyTossMashV1(&v) || v.most != U32(MashMost)) return 98; hint::now = 1u << 16 | 4; hint::at = Clock(); if (EldenNR_AllyTossMashV1(&v) != 1 || !v.shown || v.pressed != 4) return 98; hint::now = 0; hint::at = was; }
    if (StabGauge * Stabs + LandGauge != 90 || LandGauge + Stabs * StabGauge + MashMost * MashGauge != 120 || SplashGauge != 30 || MashMost != 10 || Unpaid(0) != 2 || Unpaid(1) != 1 || Unpaid(3) || !Caught({0, 0, 0}, {4, 0, 0}, {4.9f, .37f, 0}) || Caught({0, 0, 0}, {4.6f, 0, 0}, {5.4f, .37f, 0}) || Caught({0, 0, 0}, {0, 5, 0}, {0, 5.4f, 0})) return 99;
    for (float yaw = -3; yaw < 3.1f; yaw += .37f) {                                                  // the character's own space and back; forward is -Z in there
        const V a = Out({0, 0, -1}, yaw), b = carry::Own(Out({1, 2, 3}, yaw), yaw); if (std::fabs(a.x - std::sin(yaw)) > .001f || std::fabs(a.z - std::cos(yaw)) > .001f || Len(Sub(b, {1, 2, 3})) > .001f) return 90;
        const Blow w = Aim({3, 1, 2}, yaw, 8, 1, nullptr, 0, [](const V&, const V&, float&, V&) { return -1; }); if (w.kind != Ground || std::fabs(w.at.x - 3 - 8 * std::sin(yaw)) > .001f || std::fabs(w.at.y - 1) > .001f) return 91;
        const Flight f = Throw({0, 1.4f, 0}, {4, .37f, 7}, FlyS(8)); if (Len(Sub(At(f, f.s), f.to)) > .001f || Len(Sub(At(f, 0), f.from)) > .001f) return 92;
    }
    static Bone in[pose::Bones], out[pose::Bones]; for (int i = 0; i < pose::Bones; ++i) { const float* p = carry::Limp + i * 7; in[i] = {{p[0], p[1], p[2], 0}, {p[3], p[4], p[5], p[6]}, {1, 1, 1, 0}}; }
    for (const float sec : {PinS, .8f, 1.6f, HoldEndS, LandS}) { toss::Compose(in, toss::Want{sec, 1, .7f, {.2f, 1.1f, -.4f}}, out); if (Len(Sub(ChestAt(out), {.2f, 1.1f, -.4f})) > .002f || !pose::Sane(out)) return 93; }
    if (Len(Sub(ChestAt(in), {ChestDown[0], ChestDown[1], ChestDown[2]})) > .002f) return 94; Word w{9, 1, U8(Phase::Fly), 0, 2280, 0, {100, 0, 0}, 344, 1, {150, 0, 100}}; if (!Valid(w) || sizeof(TossMsg) != sizeof(relic_sys::peers::Head) + 33 || sizeof(AnswerMsg) == sizeof(TossMsg)) return 95;
    const Over_ h = Fling({0, .37f, 8}, 0, {1, 0, 3}, 1); if (Len(Sub(BackAt(h, 0), h.from)) > .001f || Len(Sub(BackAt(h, h.s + SkidS), {1, Rise[int(SkidS * PoseHz + .5f)], 3})) > .01f) return 96;
    toss::Compose(in, toss::Want{LandS, 1, 0, {0, .3f, 0}, BackN - 1.f, 1}, out); if (!pose::Sane(out) || Len(Sub(ChestAt(out), {0, .3f, 0})) > .002f) return 97;
    return 0;
}
#endif
}   // namespace toss
