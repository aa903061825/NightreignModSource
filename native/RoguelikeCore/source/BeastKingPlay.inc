// 王狼合体, who does what (rules: BeastKing.h; the natives: BeastKing.inc). Included by BeastRide.inc inside namespace beast_ride, before Travel.
//   Court   one beast with its heads, as this machine shows it: this player's own, every teammate's, and in the test build the trial beast
//   Owner   the beast's player says who is a head and when it is over (message 28). An ally's wish comes in its own word (27) and counts only from the seat
//   Head    a head's player says where it looks and what it does (27). Its sweeps, its bites, its balls and its fire are shot on its own machine and nowhere else
//   Beast   keeps its own combo; the middle head goes back into the clip for as long as a blow lasts. It breathes fire by itself when both others do
//   Quiet   an ally that presses nothing for 3 s: its head looks where the middle one looks and sweeps along with every blow of the beast
//   Time    until the change ends or both have left. For the first 15 s of it the gauge is held on every machine and the script's own clock waits (kOn, c9997.hks)
namespace king {
struct Voice { Id id{}; Look l{}; U32 seq{}; Ms at{}; bool Fresh(Ms now) const noexcept { return id && now - at <= SilentMs; } };
struct Hand { bool mine{}, light{}, hold{}, ball{}, lob{}, fire{}, follow{}, aimed{}; Position goal{}; UP who{}; };   // hold, lob: the key of a sweep or a ball is kept down; mine: played on this machine; who: whose bullets
// The blow of the beast's own that plays now, read from its queue of clips. Every clip that plays is put there again each frame and those that ended stay for a while:
// only one that moved since the last frame counts, and of two that blend the one that has just begun.
struct Watch {
    struct Entry { int clip{}; float t{}; }; Entry was[10]{}; int clip{}; float t{}; Ms movedAt{};
    bool Read_(const Entry (&q)[10], Ms now) noexcept {   // true when a new blow begins
        const Entry* best{}; for (const auto& e : q) { if (!Clawing(e.clip) || !(e.t >= 0 && e.t < 30)) continue; bool old{}; for (const auto& w : was) old |= w.clip == e.clip && w.t == e.t; if (!old && (!best || e.t < best->t)) best = &e; }
        memcpy(was, q, sizeof was); if (!best) return false; const bool fresh = best->clip != clip || best->t + .05f < t || now - movedAt > 400; clip = best->clip; t = best->t; movedAt = now; return fresh;
    }
    bool On(Ms now) const noexcept { return movedAt && now - movedAt <= 120; }
};
inline bool Struck_(UP beast, Watch& w, Ms now) noexcept {
    Watch::Entry q[10]{}; if (const UP act = ::sinner_invasion::TimeAct(beast)) for (int i = 0; i < 10; ++i) q[i] = {Read<int>(act + 0x20 + UP(i) * 0x14, -1), Read<float>(act + 0x20 + UP(i) * 0x14 + 8, -1.f)}; return w.Read_(q, now);
}
struct Court {
    Id owner{}; UP beast{}; std::uint64_t handle{}; Heard told{}; Growth grow{}; Act act[Heads]{}; Aim aim[Heads]{}; Position goal[Heads]{}; bool aimed[Heads]{};
    UP flame[Heads]{}; U8 flamed[Heads]{}, heard[Heads]{}, blazed[Heads]{}, swung[Heads]{}; Ms late[2]{}, markAt{}, statAt{}; U32 sung{}, burst[2]{}; float gauge{}, held{}, run{}, speed{}, time{}; Position feet{}; Phase said{}; bool up{}; Seen seen{};
    Watch watch{}; float claw{}, over{}, drawn[Heads]{}; Jaw jaw[2]{}; U32 swings{}, along{}, breaths{};   // claw: how much of the middle head is back in the clip; over: how much of that its own fire takes away again; drawn: how much of the weapon is there
};
inline Court courts[kStages]{}; inline Voice voices[8]{}; inline Throne throne{}; inline Wish wish{};
struct Mine_ { Ms pressAt{}, crownAt{}, tailAt{}, fireAt{}, sweepAt{}; bool light{}, ball{}, fire{}, ult{}, leave{}, node{}; Look look{}; float lens[2]{}; U32 blows{}; };
inline Mine_ my{};

inline Voice* VoiceOf(Id id, bool make) noexcept {
    Voice* slot{}; for (auto& v : voices) { if (v.id == id) return &v; if (!v.id && !slot) slot = &v; } if (!make || !id) return nullptr;
    if (!slot) { slot = voices; for (auto& v : voices) if (v.at < slot->at) slot = &v; } *slot = Voice{}; slot->id = id; return slot;
}
inline void Tell(Id from, const Look& l, U32 seq, Ms now) noexcept { if (Voice* v = VoiceOf(from, true)) if (!v->Fresh(now) || !Newer(v->seq, seq)) { v->l = l; v->seq = seq; v->at = now; } }
inline Court* CourtOf(Id owner, bool make) noexcept {
    Court* slot{}; for (auto& c : courts) { if (c.owner == owner) return &c; if (!c.owner && !slot) slot = &c; } if (!make || !slot || !owner) return nullptr; *slot = Court{}; slot->owner = owner; return slot;
}
inline UP PlayerOf(Id id) noexcept {   // the character of a head's player, on this machine
    if (!id) return 0; if (id == s.self) return s.me;
#if ELDENNR_BEAST_RIDE_TEST
    for (int i = 0; i < 2; ++i) if (id == trial::kFake + Id(i)) return trial::Alive(trial::fakes[i].u);
#endif
    for (const auto& m : s.mates) if (m.id == id) return Here(m); return 0;
}
inline Phase Now(const Court& c, Ms now) noexcept { return c.told.At(now); }
// This player is a head of an ally's beast, or sits on one that can still merge.
inline Court* Mount() noexcept { return s.rider.Riding() && s.rider.beast ? CourtOf(s.rider.beast, false) : nullptr; }
inline bool Inside() noexcept { return wish.want; }
inline bool Mutes(int key) noexcept { return wish.want || (key == 17 && (body::mutes[0].load() >> 17 & 1)); }
inline bool Reigns() noexcept { return throne.Holds(); }                                                  // this player's own beast is merged
#if ELDENNR_BEAST_RIDE_TEST
inline void Rules_(Throne& t, const Owner& seats, Id owner, bool up, Ms now) noexcept;
}   // namespace king
#include "BeastKingTest.inc"
namespace king {
#endif

// ---- where a head looks
inline Position World_(const Position& feet, float yaw, float size, const V& p) noexcept { const V o = pose::Turn(pose::AboutY(yaw + kPi), Mul(p, size)); return {feet.x + o.x, feet.y + o.y, feet.z + o.z, 1.f}; }
inline V Local_(const Position& feet, float yaw, float size, const Position& p) noexcept { return Mul(pose::Turn(pose::AboutY(-(yaw + kPi)), {p.x - feet.x, p.y - feet.y, p.z - feet.z}), 1 / size); }
inline V Neck_(const Seen& seen, int h) noexcept { return seen.laid ? seen.foot[h] : V{-K[h] * OutM, 2.05f, -2.6f}; }
// The lock, else the enemy the game picked near the middle of the screen, else what the camera looks at.
inline bool Sight(const Position& feet, const Position& neck, bool side, Position& goal) noexcept {
    for (const UP chr : {s.me, s.beast}) if (chr && body::Locked(chr)) { const Position p = Read<Position>(chr + 0xE0); if (SN::Finite(p) && Dist(p, feet) < 60) { goal = p; return true; } }
    float at[3]{}, axis[3]{}; if (!::quest::jiahao::CameraBasis(at, axis)) return false; V eye{at[0], at[1], at[2]}, f{axis[0], axis[1], axis[2]}; const V to{neck.x - eye.x, neck.y - eye.y, neck.z - eye.z};
    static float sign = 1; const float far_ = Len(to), along = Dot(f, to); if (far_ > 30) return false; if (far_ > 2 && std::fabs(along) > .6f * far_) sign = along < 0 ? -1.f : 1.f; f = Mul(f, sign);
    Position p{}; if (body::Soft(s.me, p) || (s.beast && body::Soft(s.beast, p))) { const V t{p.x - eye.x, p.y - eye.y, p.z - eye.z}; const float n = Len(t); if (n > .5f && n < 45 && Dot(t, f) > .9f * n && Flat(p, neck) > .5f) { goal = p; return true; } }
    const float near_ = far_ * .8f; float t = side ? 22.f : 26.f; if (f.y < -.01f) t = std::min(t, std::max(near_, (feet.y + .5f - eye.y) / f.y));
    goal = {eye.x + f.x * t, eye.y + f.y * t, eye.z + f.z * t, 1.f}; return SN::Finite(goal);
}
inline bool Down(int key) noexcept { return Held(s.me, key) > 0 || (s.beast && Held(s.beast, key) > 0); }

// ---- 27: this head's word. face: a heading, as everywhere in here
inline Look Say_(Id beast, bool want, const Act& a, const Position& neck, const Position& goal, U32 serial) noexcept {
    const float x = goal.x - neck.x, y = goal.y - neck.y, z = goal.z - neck.z, flat = std::sqrt(x * x + z * z), far_ = std::sqrt(flat * flat + y * y); Look l{};
    l.beast = beast; l.serial = serial ? serial : 1; l.want = U8(want); l.mode = a.mode; l.count = a.count; l.follow = U8(U8(a.follow) | a.hand << 1); l.face = PackFace(flat > .01f ? std::atan2(x, z) : 0.f); l.pitch = std::int16_t(std::lround(std::atan2(y, std::max(flat, .01f)) * 10000));
    l.dist = std::uint16_t(std::clamp(far_ * 100, 0.f, 65535.f)); l.ms = std::uint16_t(std::clamp(a.t * 1000, 0.f, 65535.f)); return l;
}
inline Position Pointed(const Look& l, const Position& neck) noexcept { const float a = UnpackFace(l.face), p = float(l.pitch) / 10000, d = std::max(float(l.dist) / 100, .5f); return {neck.x + std::sin(a) * std::cos(p) * d, neck.y + std::sin(p) * d, neck.z + std::cos(a) * std::cos(p) * d, 1.f}; }

// A rider can be hit , and its beast takes most of that: not one who is a head, or every blow at the beast would count again for each of them.
inline void Unveil(UP chr) noexcept { if (chr && SN::HasEffect(chr, kVeil)) { (void)HitOff(chr, false); (void)SN::RemoveEffect(chr, kVeil); static U32 said{}; if (++said <= 60) Log("BEAST_KING_VEIL|chr=%p|on=0", reinterpret_cast<void*>(chr)); } }
inline void Veil(UP chr) noexcept { if (chr) (void)HitOff(chr, true); if (chr && !SN::HasEffect(chr, kVeil)) { SN::ApplyHere(chr, kVeil); static U32 said{}; if (++said <= 60) Log("BEAST_KING_VEIL|chr=%p|on=1|has=%u", reinterpret_cast<void*>(chr), unsigned(SN::HasEffect(chr, kVeil))); } }
inline void Dark(Court& c, bool same) noexcept { for (auto& h : c.flame) { if (h && same) fx::Drop(h, true); h = 0; } }
inline void Clear(Court& c, bool same, const char* why) noexcept {   // everything this beast had put on, off again
    const int at = int(&c - courts); Dark(c, same); Lower(at); if (same && c.beast && SN::Resolve(s.world, c.handle) == c.beast && SN::HasEffect(c.beast, kOn)) (void)SN::RemoveEffect(c.beast, kOn);
    if (c.up && !Quiet()) { const auto t = Count(at); Log("BEAST_KING_END|owner=%llx|why=%s|posed=%u|kept=%u|missed=%u", c.owner, why, t.wrote, t.kept, t.missed); }
    const Id owner = c.owner; const Heard told = c.told; c = Court{}; c.owner = owner; c.told = told;
}
inline void Reset(UP world) noexcept {
    for (auto& c : courts) if (c.owner) { Clear(c, world != 0, "reset"); c = Court{}; }
    Disarm(world, "reset");
#if ELDENNR_BEAST_RIDE_TEST
    trial::DropPosts(world, "reset");
#endif
    if (world) { if (s.me == LocalPlayer()) Unveil(s.me); for (const auto& m : s.mates) Unveil(Here(m)); }
    for (auto& v : voices) v = Voice{}; const U32 serial = throne.serial; throne = Throne{}; throne.serial = serial; wish.Drop(); my = Mine_{}; body::muted[0] = body::muted[1] = 0; body::mutes[0] = body::mutes[1] = 0; lensX = lensZ = 0;
}
// The mouth of a head in the world, and where it points.
inline bool Mouth(const Court& c, const Seen& seen, int h, Position& at, V& way) noexcept {
    if (!seen.laid || !carry::Point(c.beast, MouthOf[h], at) || Dist(at, c.feet) > 14) return false; way = pose::Turn(pose::AboutY(Heading(c.beast) + kPi), seen.way[h]); return true;
}
// A ball goes to what its player looks at, as long as that is about where the mouth points.
inline V Straight(const Position& mouth, const V& way, const Position& goal, bool aimed) noexcept { const V to = Norm({goal.x - mouth.x, goal.y - mouth.y, goal.z - mouth.z}, way); return aimed && Dist(goal, mouth) > 1.5f && Dot(to, way) > .8f ? to : way; }
// One beast, this frame. hand: what the head's player does, when it is played here.
template <class Hands> inline void Hold(Court& c, UP lord, UP beast, const SN::Identity& dog, bool own, Ms now, float dt, Hands&& hands) noexcept {
    const int at = int(&c - courts); const Phase phase = Now(c, now); const bool merged = Merged(phase); const Position feet = SN::CurrentPoint(beast); const float yaw = Heading(beast);
    if (!SN::Finite(feet) || !std::isfinite(yaw)) return;
    if (c.beast != beast || c.handle != dog.handle) { if (c.beast) Clear(c, true, "beast"); c.beast = beast; c.handle = dog.handle; c.feet = feet; c.statAt = now; }
    c.grow.Tick(phase, c.told.c.head[0] != 0, c.told.c.head[1] != 0, dt);
    if (phase != c.said) { Log("BEAST_KING_PHASE|owner=%llx|%u->%u|serial=%u|left=%llx|right=%llx|own=%u", c.owner, unsigned(c.said), unsigned(phase), c.told.c.serial, c.told.c.head[0], c.told.c.head[1], unsigned(own)); c.said = phase; }
    if (!c.grow.on) { if (c.up) { const float held = c.held; Clear(c, true, "over"); c.held = held; } return; }   // merged again in the same change: no more time
    if (!Hook()) return; body::EveryFrame(beast, now); if (lord && lord != s.me) body::EveryFrame(lord, now);
    if (!c.up) { c.up = true; c.time = 0; c.feet = feet; float full{}; const UP skill = Skill(lord, full); c.gauge = skill ? Read<float>(skill + 0x14) : 0; for (int h = 0; h < Heads; ++h) { c.aim[h] = Aim{}; c.act[h].Stop(); c.heard[h] = c.act[h].count; } }
    // the change waits: the gauge here, the script's clock by the row
    if (merged && c.gauge > 0 && c.held < MoreS) { c.held += dt; float full{}; if (const UP skill = Skill(lord, full)) { const float g = Read<float>(skill + 0x14); if (std::isfinite(g) && g < c.gauge) (void)SN::SetValue(skill + 0x14, std::bit_cast<U32>(c.gauge)); else if (g > c.gauge && g <= full) c.gauge = g; } }
    if (now - c.markAt > 100) { c.markAt = now; const bool has = SN::HasEffect(beast, kOn); if (merged && !has) SN::ApplyHere(beast, kOn); else if (!merged && has) (void)SN::RemoveEffect(beast, kOn); }
    // one roar as it begins to grow; it can be played all the while
    if (phase == Phase::Grow && c.sung != c.told.c.serial) { c.sung = c.told.c.serial; if (now - c.told.at < 900) Say(beast, kRoar, MouthOf[Middle]); Log("BEAST_KING_ROAR|owner=%llx|late_ms=%u", c.owner, unsigned(now - c.told.at)); }
    // how fast it runs
    c.time += dt; if (dt > 0) { const float v = Flat(feet, c.feet) / dt; if (v < 60) c.speed += (v - c.speed) * std::min(1.f, dt / .15f); } c.feet = feet; const float run = std::clamp((c.speed - 3.f) / 6.f, 0.f, 1.f); c.run += (run - c.run) * std::min(1.f, dt / .2f);
    // every head: what it does, where it looks
    const Seen eye = c.seen; const float size = c.grow.size; const bool plays = phase == Phase::Reign; Hand hand[Heads]{}; int events[Heads]{};
    const Id ids[Heads] = {c.told.c.head[0], c.told.c.head[1], c.owner};
    if (Struck_(beast, c.watch, now) && plays) { const float land = LandsAt(c.watch.clip); for (int h = 0; h < 2; ++h) c.late[h] = land < 0 ? 0 : now + Ms(std::max(0.f, land - c.watch.t - StrikeS) * 1000) + FollowMs[h]; if (land >= 0 && c.swings < 200) { ++c.swings; Log("BEAST_KING_CLAW|owner=%llx|clip=%d|t=%.2f|lands=%.2f", c.owner, c.watch.clip, double(c.watch.t), double(land)); } }
    const bool blow = plays && c.watch.On(now), breathes = c.act[Middle].mode == Fire; c.over = Clamp(c.over + (breathes ? dt / .12f : -dt / .25f), 0, 1); c.claw = Clamp(c.claw + (blow ? dt / .1f : -dt / .3f), 0, 1);
    for (int h = Heads - 1; h >= 0; --h) {   // the middle one first: the others may look where it looks
        if (!ids[h]) { c.act[h].Stop(); c.aimed[h] = false; continue; }
        Act& a = c.act[h]; const Position neck = World_(feet, yaw, size, Neck_(eye, h)); hand[h] = hands(h, ids[h], neck); const Hand& x = hand[h];
        if (x.mine) {
            c.goal[h] = x.follow ? c.goal[Middle] : x.goal; c.aimed[h] = x.follow ? c.aimed[Middle] : x.aimed;
            if (!plays) a.Stop(); else {
                const U8 strike = h != Middle && c.jaw[h] == Jaw::Steel ? U8(Slash) : U8(Bite);
                if (h == Middle) { const Act &l = c.act[Left], &q = c.act[Right]; if (l.mode == Fire && q.mode == Fire && std::max(l.t, q.t) < FireS - .6f && a.mode == Idle && a.Press(Fire, true)) { ++c.breaths; Log("BEAST_KING_CHORUS|owner=%llx|n=%u", c.owner, c.breaths); } }
                else if (x.follow) { if (c.late[h] && now >= c.late[h]) { if (a.mode == Idle) { c.late[h] = 0; ++c.along; (void)a.Press(strike, true); } else if (now - c.late[h] > 250) c.late[h] = 0; } }
                else { c.late[h] = 0; if (x.fire && a.Press(Fire) && x.who == s.me) my.fireAt = 0; if (x.ball || (x.lob && a.mode == Idle)) (void)a.Press(Spit); if (x.light || (x.hold && a.mode == Idle)) (void)a.Press(strike); }
                events[h] = a.Tick(dt);
            }
        } else {
            const Voice* v = VoiceOf(ids[h], false); const bool fresh = v && v->Fresh(now) && v->l.beast == c.owner; (void)a.Tick(dt);
            if (fresh && plays) a.Told(v->l.mode, v->l.count, v->l.follow, float(v->l.ms) / 1000 + float(std::min<Ms>(now - v->at, 400)) / 1000); else if (!plays) a.Stop();
            if (fresh) { c.goal[h] = Pointed(v->l, neck); c.aimed[h] = true; } else if (h != Middle) { c.goal[h] = c.goal[Middle]; c.aimed[h] = c.aimed[Middle]; } else c.aimed[h] = false;
        }
        const V to = c.aimed[h] ? Sub(Local_(feet, yaw, size, c.goal[h]), Neck_(eye, h)) : V{-std::sin(K[h] * .35f) * 6, -1.2f, -6}; Ease(c.aim[h], Toward(h, to), a.mode == Fire && a.t > .3f, dt);
    }
    View v{}; v.size = size; v.lead = c.grow.lead; v.run = c.run; v.time = c.time; v.claw = c.claw * (1 - c.over);
    for (int h = 0; h < Heads; ++h) { const Act& a = c.act[h]; c.drawn[h] = Drawn(c.drawn[h], h != Middle && a.mode == Slash, dt); v.part[h] = {c.aim[h], a.mode, a.t, h == Middle ? 1.f : c.grow.part[h], a.hand, c.drawn[h]}; }
    // the weapons in the side heads' jaws
    for (int h = 0; h < 2; ++h) if (merged && ids[h]) { const Act& a = c.act[h]; const bool swings = a.mode == Slash; c.jaw[h] = Arm(c.owner, at, h, ids[h], PlayerOf(ids[h]), beast, size, c.drawn[h] > 0, swings && a.t >= kTrailFrom && a.t < kTrailTo, swings && a.t >= .5f && a.t - dt < .5f, s.world, now); } else c.jaw[h] = Jaw::Teeth;
    c.seen = Put(at, dog, v, (c.grow.part[0] > 0 ? PartOf[0] : 0) | (c.grow.part[1] > 0 ? PartOf[1] : 0));
    // out of the mouths
    for (int h = 0; h < Heads; ++h) {
        const Act& a = c.act[h]; Position mouth{}; V way{}; const bool burning = a.mode == Fire && a.t < FlameS && plays, kindles = a.mode == Spit && a.t < SpatS + .06f && plays, begun = a.mode != Idle && a.count != c.heard[h]; if (!burning && !kindles && c.flame[h]) fx::Drop(c.flame[h], !plays);
        const bool whirs = a.mode == Slash && a.t >= StrikeS - .1f && c.swung[h] != a.count;
        if (!begun && !burning && !kindles && !whirs && !(events[h] & (Act::Snap | Act::Burn))) { if (a.mode == Idle) c.heard[h] = a.count; continue; }
        if (!Mouth(c, eye, h, mouth, way)) continue;
        if (begun) { c.heard[h] = a.count; if (a.mode == Fire || a.mode == Bite) Say(beast, a.mode == Fire ? kRoar : kBite, MouthOf[h]); }
        if (whirs) { c.swung[h] = a.count; for (const Tone& x : kSwing) Say(beast, x, MouthOf[h]); }
        if (burning && a.t >= FireIn - .06f && c.blazed[h] != a.count) { c.blazed[h] = a.count; Say(beast, kBurn, MouthOf[h]); }   // one 2.4 s rush of flame, as long as the breath
        if (burning || kindles) { if (c.flame[h] && c.flamed[h] != a.count) fx::Drop(c.flame[h], true); c.flamed[h] = a.count; Flame(c.flame[h], kindles ? kKindle : kFlame[h == Middle ? 0 : 1], mouth, way); }
        if (a.mode == Spit && a.t >= SpatS && c.blazed[h] != a.count) { c.blazed[h] = a.count; Say(beast, kBite, MouthOf[h]); }   // a bark as it leaves
        if (!hand[h].who) continue;
        if (events[h] & Act::Snap && a.mode == Spit) { ++my.blows; (void)Shoot(hand[h].who, Ball, mouth, Straight(mouth, way, c.goal[h], c.aimed[h])); }   // it bursts where it strikes or after 22 m (Bullet 1264186, 1264187)
        else if (events[h] & Act::Snap) {   // a sweep reaches as far as its arc, teeth only what is before them
            const bool sweeps = a.mode == Slash; const float r = sweeps ? 1.1f : .1f * size; ++my.blows; (void)Shoot(hand[h].who, sweeps ? a.follow ? SweepFollow : Sweep : Bite_, {mouth.x + way.x * r, mouth.y + way.y * r, mouth.z + way.z * r, 1.f}, way, sweeps ? SourceOf(c.owner, h) : PC::kSourceNone);
        }
        if (events[h] & Act::Burn) { ++my.blows; (void)Shoot(hand[h].who, h == Middle ? FireMid : FireSide, mouth, way); }
    }
    for (int h = 0; h < 2; ++h) if (c.grow.since[h] > 0 && c.burst[h] != c.told.c.serial) {   // a head comes out
        c.burst[h] = c.told.c.serial; const Position p = World_(feet, yaw, size, Neck_(eye, h)); if (const UP me = LocalPlayer()) (void)fx::Once(me, kBurst, {p.x, p.y, p.z, 1}, yaw);
    } else if (c.grow.since[h] <= 0 && c.grow.part[h] <= 0) c.burst[h] = 0;

    for (int h = 0; h < 2; ++h) if (merged && ids[h] && c.grow.since[h] > .18f) Veil(PlayerOf(ids[h]));
    if (now - c.statAt >= 5000) { c.statAt = now; const auto t = Count(at); if (!Quiet()) Log("BEAST_KING_FIT|owner=%llx|phase=%u|size=%.2f|posed=%u|kept=%u|missed=%u|snout=%.2f|speed=%.1f|gauge=%.2f|held=%.1f|modes=%u%u%u|blows=%u|strong=%.2f|claw=%.2f|along=%u|every=%d,%d", c.owner, unsigned(phase), double(size), t.wrote, t.kept, t.missed, double(t.low), double(c.speed), double(c.gauge), double(c.held), c.act[0].mode, c.act[1].mode, c.act[2].mode, my.blows, double(strong.load()), double(v.claw), c.along, Read<int>(beast + body::kRate, -9), lord ? Read<int>(lord + body::kRate, -9) : -9); }
}

inline void Rules_(Throne& t, const Owner& seats, Id owner, bool up, Ms now) noexcept {
    for (const auto& v : voices) if (v.id && v.l.beast == owner && v.Fresh(now)) {
        const int at = seats.Of(v.id); const bool sits = at >= 0 && seats.sat[at];
        if (up && v.l.want && sits && now - v.at < 1000) { if (t.Ask(v.id, now)) Log("BEAST_KING_JOIN|beast=%llx|ally=%llx|head=%d|serial=%u", owner, v.id, t.Of(v.id), t.serial); }
        else if (!v.l.want && t.Of(v.id) >= 0 && Merged(t.phase)) { Log("BEAST_KING_LEAVE|beast=%llx|ally=%llx|why=key", owner, v.id); t.Leave(v.id); }
    }
    for (const Id id : {t.head[0], t.head[1]}) if (id && Merged(t.phase) && seats.Of(id) < 0) { Log("BEAST_KING_LEAVE|beast=%llx|ally=%llx|why=seat", owner, id); t.Leave(id); }
    t.Tick(up, now);
}
inline void Rule(const SN::Reading& me, Ms now, float dt, bool rose) noexcept {
#if ELDENNR_BEAST_RIDE_TEST
    trial::Posts(me, now);
#endif
    // this player's own beast
    const bool node = s.beast && s.open && SN::HasEffect(s.me, kNode); if (node != my.node) { my.node = node; Log("BEAST_KING_NODE|on=%u", unsigned(node)); }
    if (rose) throne.Rise();
    Rules_(throne, s.own, s.self, node, now);
    if (throne.Holds() && s.keep.Up()) { (void)s.keep.Ease(now); (void)s.keep.Put(now); }   // the mouths are for biting: whom it holds is put down, also out of a charge (大狗嚼嚼嚼) or when it was just being taken up
    // the seat: the ultimate key merges, jump or roll parts again
    Court* seat = Mount(); const Phase there = seat ? Now(*seat, now) : Phase::None; const bool sits = s.rider.kind == Kind::Seated && seat && seat->told.Fresh(now); const int as = seat ? seat->told.Of(s.self) : -1;
    const bool room = sits && (Merged(there) ? as >= 0 || !seat->told.c.head[0] || !seat->told.c.head[1] : there == Phase::None);
    const bool ult = s.me && (Held(s.me, 17) > 0 || (room && (body::Requests(s.me) >> 17 & 1)));
    if (ult && !my.ult) { if (room && !wish.want) (void)wish.Ask(now); static U32 said{}; if (seat && ++said <= 60) Log("BEAST_KING_KEY|room=%u|asked=%u|phase=%u|used=%u|held=%.2f", unsigned(room), unsigned(wish.want), unsigned(there), unsigned(seat->told.c.used), double(Held(s.me, 17))); }
    my.ult = ult; const bool wanted = wish.want; if (my.leave) { my.leave = false; if (wish.want) { wish.Drop(); Log("BEAST_KING_PART|why=key"); } }
    wish.Tick(sits, as >= 0, Merged(there), now); if (wish.want && !wish.in) my.pressAt = now; if (wanted && !wish.want) my.tailAt = now;
    body::mutes[0] = wish.want ? 0xffffffffu : room ? 1u << 17 : 0u; body::muted[0] = wish.want || room ? s.me : 0;
    // the keys of this player's side head: the light attack sweeps, the heavy one spits a ball, the guard (or the skill beside it) breathes fire
    const bool lightDown = Down(0), ballDown = Down(1), fireDown = Down(2) || Down(3); const bool light = lightDown && !my.light, ball = ballDown && !my.ball, fire = fireDown && !my.fire; my.light = lightDown; my.ball = ballDown; my.fire = fireDown; if (fire) my.fireAt = now; if (light || ball || fire || !wish.want) my.pressAt = now;
    const auto own = [&](const Position& feet, const Position& neck, bool side) {
        Hand x{}; x.mine = true; x.who = s.me; x.aimed = Sight(feet, neck, side, x.goal); if (!side) return x;
        x.light = light; x.hold = lightDown; x.ball = ball; x.lob = ballDown; x.fire = my.fireAt && now - my.fireAt < 900; x.follow = !lightDown && !ballDown && !fireDown && now - my.pressAt >= IdleMs; return x;
    };
    // every beast this machine shows
    UP mineBeast{}; Tidy(s.world, now);
    const auto run = [&](Id owner, UP lord, UP beast) {
        Court* c = CourtOf(owner, beast != 0); if (!c) return; if (!beast) { if (c->beast) Clear(*c, true, "gone"); c->held = 0; return; }
        if (owner == s.self) c->told.Take(throne.Word(now), now);
#if ELDENNR_BEAST_RIDE_TEST
        if (owner == trial::kDog) c->told.Take(trial::dogThrone.Word(now), now);
#endif
        if (!c->up && !Merged(Now(*c, now))) { if (c->beast != beast) c->beast = 0; return; }
        const auto r = SN::ReadActor(s.world, beast); if (!r.valid) return; const Position feet = SN::CurrentPoint(beast); if (owner == s.self || c->told.Of(s.self) >= 0) mineBeast = beast;
        Hold(*c, lord, beast, r.identity, owner == s.self, now, dt, [&](int h, Id id, const Position& neck) -> Hand {
            if (id == s.self && (h == Middle ? owner == s.self : wish.want)) { const Hand x = own(feet, neck, h != Middle); my.look = Say_(owner, wish.want, c->act[h], neck, x.follow ? c->goal[Middle] : x.goal, c->told.c.serial); return x; }
#if ELDENNR_BEAST_RIDE_TEST
            Hand x{}; if (trial::Plays(*c, h, id, neck, x)) return x;
#endif
            return Hand{};
        });
    };
    run(s.self, s.me, s.beast); for (const auto& m : s.mates) if (m.id) run(m.id, Here(m), BeastFor(m.id));
#if ELDENNR_BEAST_RIDE_TEST
    run(trial::kDog, 0, trial::Dog());
#endif
    for (auto& c : courts) if (c.owner && c.owner != s.self) { bool here = false; for (const auto& m : s.mates) here |= m.id == c.owner;
#if ELDENNR_BEAST_RIDE_TEST
        here |= c.owner == trial::kDog;
#endif
        if (!here) { Clear(c, true, "left"); c = Court{}; } }
    static Ms strongAt{}; if (mineBeast && now - strongAt > 250) { strongAt = now; strong = Strength(mineBeast); }
    // nobody stays unseen who is not a head right now
    if (now - my.sweepAt > 100) {
        my.sweepAt = now; const auto head = [&](Id id) { for (const auto& c : courts) if (c.owner && c.up && Merged(Now(c, now)) && c.told.Of(id) >= 0) return true; return false; };
        if (!head(s.self)) Unveil(s.me); for (const auto& m : s.mates) if (m.id && !head(m.id)) Unveil(Here(m));
#if ELDENNR_BEAST_RIDE_TEST
        for (int i = 0; i < 2; ++i) if (!head(trial::kFake + Id(i))) Unveil(trial::Alive(trial::fakes[i].u));
#endif
    }
    // the camera of a head: over its own neck
    float x = 0, z = 0; if (wish.in && seat && seat->beast && as >= 0) { const float yaw = Heading(seat->beast), n = std::sin(yaw), k = std::cos(yaw), side = K[as] * 1.1f, front = 1.7f; if (std::isfinite(yaw)) { x = n * front + k * side; z = k * front - n * side; } }
    const float u = std::min(1.f, dt / .18f); my.lens[0] += (x - my.lens[0]) * u; my.lens[1] += (z - my.lens[1]) * u; lensX = my.lens[0]; lensZ = my.lens[1]; (void)me;
}
inline void LeaveKey() noexcept { my.leave = true; }

// ---- the room: 27 = a head's word, 28 = the owner's
#pragma pack(push, 1)
struct LookMsg { relic_sys::peers::Head h; Look l; };
struct CrownMsg { relic_sys::peers::Head h; Crown c; };
#pragma pack(pop)
inline bool Take(Id from, const relic_sys::peers::Head& h, const U8* buf, int n, Ms now) noexcept {
    if (h.type == 27 && n == int(sizeof(LookMsg))) { LookMsg m; memcpy(&m, buf, sizeof m); if (!Valid(m.l)) return false; Tell(from, m.l, h.seq, now); return true; }
    if (h.type == 28 && n == int(sizeof(CrownMsg))) { CrownMsg m; memcpy(&m, buf, sizeof m); if (!Valid(m.c)) return false; if (Court* c = CourtOf(from, true)) c->told.Take(m.c, now); return true; }
    return false;
}
inline void Speak(const sinner_invasion::coop::PartyV1& p, Ms now) noexcept {
    const bool crown = my.node || throne.phase != Phase::None; if (crown && (throne.dirty || now - my.crownAt >= (throne.phase == Phase::None ? BeatMs : Ms(200)))) {
        CrownMsg m{}; m.h = relic_sys::peers::Make(static_cast<relic_sys::peers::Type>(28), p, ++s.seq); m.c = throne.Word(now); relic_sys::peers::SendAll(p, &m, sizeof m); throne.dirty = false; my.crownAt = now;
    }
    const bool head = wish.want || (my.tailAt && now - my.tailAt < 1500) || throne.phase == Phase::Reign; if (!head) return;
    Look l = my.look; if (!Reigns()) { l.want = U8(wish.want); if (wish.want || !l.beast) l.beast = s.rider.beast; if (!wish.want) l.mode = Idle; } if (!l.serial) l.serial = 1; if (!l.beast) return;
    LookMsg m{}; m.h = relic_sys::peers::Make(static_cast<relic_sys::peers::Type>(27), p, ++s.seq); m.l = l; relic_sys::peers::SendAll(p, &m, sizeof m);
}
#ifdef NATIVE_SELFTEST
inline int Fixtures() noexcept {
    U32 num{}, den{}; strong = 1; const float want[Blows] = {0, 0, .5f, .7333f, .4667f, 1, .4167f};
    for (U32 k = 0; k < Blows; ++k) { const bool own = k <= SweepFollow; if (Scale(kBlow + k, num, den) == own || (!own && std::fabs(float(num) / float(den) - want[k]) > .001f)) return 40; } if (Scale(kBlow + Blows, num, den) || Scale(kBlow - 1, num, den)) return 41;
    strong = 3.55f; if (!Scale(kBlow + Ball, num, den) || std::fabs(float(num) / float(den) * Through(Raw) - Share[Ball] * Through(Raw * 3.55f)) > .1f) return 42; strong = 1;
    for (float yaw = -3; yaw < 3.1f; yaw += .37f) {   // there and back; to the right of the beast is -X in the pose; a word is read the way it was said
        const Position feet{10, 2, -4, 1}, right{feet.x + std::cos(yaw) * 3, 2, feet.z - std::sin(yaw) * 3, 1}, ahead{feet.x + std::sin(yaw) * 3, 2, feet.z + std::cos(yaw) * 3, 1};
        const V r = Local_(feet, yaw, 1, right), a = Local_(feet, yaw, 1, ahead); if (std::fabs(r.x + 3) > .001f || std::fabs(a.z + 3) > .001f) return 43; if (Dist(World_(feet, yaw, 1.3f, Local_(feet, yaw, 1.3f, right)), right) > .001f) return 44;
        Act act{}; const Position goal{feet.x + std::sin(yaw + 1) * 7, 3.5f, feet.z + std::cos(yaw + 1) * 7, 1}; const Look l = Say_(9, true, act, feet, goal, 3); if (!Valid(l) || Dist(Pointed(l, feet), goal) > .03f) return 45;
    }
    alignas(16) U32 out[4]{1, 0, 0, 0}; partsBefore = reinterpret_cast<UP>(+[](UP, U32* o) -> U32* { return o; }); Parade(2, 77, 4); if (Parts(77, out)[0] != 5) return 46; out[0] = 1; if (Parts(78, out)[0] != 1) return 46; Parade(2, 77, 0); if (Parts(77, out)[0] != 1 || showing) return 46; partsBefore = 0;
    if (body::Hushed(1106, 0xffffffffu, [] { return 1; }) != 0 || body::Hushed(1109, 0xffffffffu, [] { return -1; }) != 0 || body::Hushed(1106, 1u << 17, [] { return 1; }) != -1 || body::Hushed(1106, 1u << 17, [] { return 17; }) != 0 || body::Hushed(1109, 1u << 17, [] { return -1; }) != -1 || body::Hushed(1106, 0x3000fu, [] { return 19; }) != -1) return 47;
    {   // asked from the seat only; left with the seat; a second word of the same ride does not ask twice
        for (auto& v : voices) v = Voice{}; Throne t; Owner o; Look l{}; l.beast = 1; l.serial = 1; l.want = 1; Tell(7, l, 1, 1000); Rules_(t, o, 1, true, 1000); if (t.phase != Phase::None) return 48;
        o.rider[0] = 7; o.sat[0] = true; Rules_(t, o, 1, true, 1010); if (t.phase != Phase::Grow || t.Of(7) != 0) return 48; l.want = 0; Tell(7, l, 0, 1020); Rules_(t, o, 1, true, 1020); if (t.Of(7) != 0) return 49;   // an old packet
        Tell(7, l, 2, 1030); Rules_(t, o, 1, true, 1030); if (t.phase != Phase::Over) return 49; t.Tick(true, 1030 + OverMs); Tell(7, Look{1, 1, 1}, 3, 1500); Rules_(t, o, 1, false, 1510); if (t.phase != Phase::None) return 49; Rules_(t, o, 1, true, 1520); if (t.phase != Phase::Grow || t.serial != 2) return 49; for (auto& v : voices) v = Voice{};
    }
    {   // the weapon is where the jaws have it, whichever way the copy that carries it stands
        const auto turned = [](float yaw, float x, float y, float z) { const Q q = pose::AboutY(yaw + kPi); return Axes{pose::Turn(q, {1, 0, 0}), pose::Turn(q, {0, 1, 0}), pose::Turn(q, {0, 0, 1}), {x, y, z}}; };
        for (float a = -3; a < 3.1f; a += .71f) {
            const Axes beast = turned(a, 100, 5, -40), copy = turned(a + 1.3f, 103, 5.5f, -41); const Blade b{{1, 2.5f, -3}, pose::Unit({.3f, .5f, -.2f, .7f}), {}}; V at{}; Q q{}; Hand_(beast, copy, b, at, q);
            if (Len(Sub(Out(copy, at), Out(beast, b.at))) > .001f) return 60; const V p{.2f, -1.4f, .1f}, want_ = Sub(Out(beast, Add(b.at, pose::Turn(b.r, p))), Out(beast, b.at)), got = Sub(Out(copy, Add(at, pose::Turn(q, p))), Out(copy, at)); if (Len(Sub(want_, got)) > .001f) return 61;
        }
    }
    {   // a blow is seen once: the clip before it that stays in the queue, a hit stop and the next blow of the same kind
        Watch w; Watch::Entry q[10]{}; const auto step = [&](int a, float at, int b, float bt, Ms now) { q[0] = {a, at}; q[1] = {b, bt}; return w.Read_(q, now); };
        if (!step(3000, .02f, 0, 0, 100) || step(3000, .04f, 0, 0, 120) || !w.On(130)) return 62; if (!step(3000, .9f, 3001, .01f, 140) || w.clip != 3001) return 62; if (step(3000, .9f, 3001, .03f, 160) || w.clip != 3001) return 62;
        if (step(3000, .9f, 3001, .03f, 200) || !w.On(260) || w.On(400)) return 63; if (step(3000, .9f, 3001, .05f, 300)) return 63; if (step(0, 0, 3001, .5f, 310) || !step(0, 0, 3001, .0f, 320) || step(2000, .5f, 0, 0, 340)) return 63; if (LandsAt(303001) != .5f || LandsAt(2000) >= 0) return 63;
    }
    {   // a ball for every press, on and on while the key is kept down, also while the breath cools down; it flies to the goal, but never out of the side of the mouth
        Act a; (void)a.Press(Fire); for (int i = 0; i < 400 && a.mode != Idle; ++i) (void)a.Tick(1.f / 60); if (a.mode != Idle || a.May(Fire) || !a.Press(Spit)) return 64; int balls = 0; for (int i = 0; i < 180; ++i) { if (a.Tick(1.f / 60) & Act::Snap) ++balls; if (a.mode == Idle) (void)a.Press(Spit); } if (balls != 3) return 64;
        const Position m{0, 2, 0, 1}; if (Len(Sub(Straight(m, {0, 0, 1}, {3, 2, 10, 1}, true), Norm({3, 0, 10}, {}))) > .001f || Straight(m, {0, 0, 1}, {10, 2, 1, 1}, true).z != 1 || Straight(m, {0, 0, 1}, {3, 2, 10, 1}, false).z != 1) return 65;
    }
    return spell::Fixtures();
}
#endif
}   // namespace king
void HitSeen(std::uintptr_t module, std::uintptr_t hit) noexcept { if (!dead && state == 1) king::Hit(module, hit); }
bool HitScale(unsigned attack, unsigned& num, unsigned& den) noexcept { return king::Scale(attack, num, den); }
void HitRates(std::uintptr_t frame, float correction) noexcept { if (!dead) king::spell::Done(frame, correction); }
