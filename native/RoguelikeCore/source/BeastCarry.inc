// 叼起倒地队友 and 衔剑, the game side (rules and maths: BeastCarry.h). Included by BeastRide.inc inside namespace beast_ride.
//   Mouth     dummies 306 / 307 on the beast's Head (scripts/mouth_dmy.py): between the jaws, and half a metre along the muzzle

//             frame and hangs its pose up by the waist (BeastRideBody.inc); its own machine settles where it really is
//   Seconds   PlayerIns+0x71C is the game's own pause of the near-death seconds (0x674eb0): above 0 they neither run nor refill
//   Sword     1264122 on a player (衔剑) -> 1264123 on its beast on every machine, because the script that picks the moves runs on each copy.
//             Off while the mouth is full
namespace carry {
inline constexpr U32 kSwordNode = 1264122u, kSwordOn = 1264123u, kDepthRow = 1264158u, kToughNode = 1264125u, kToughOn = 1264126u;   // reg/marker-definitions.json
inline constexpr int kDepthFirst = 5, kDepthLast = 20;                                                           // 深渊 5..20 on the owner's beast
inline constexpr UP kDownState = 0x710, kSecondsLeft = 0x718, kPause = 0x71c;
inline bool Downed(UP chr) noexcept { return chr && Read<UP>(chr) == imageBase + SN::PlayerVtable && Read<U8>(chr + kDownState) == 1; }
inline bool Point(UP beast, int dmy, Position& out) noexcept {
    alignas(16) PC::Mat4 m{}; if (!Fn<bool(__fastcall*)(void*, const int*, PC::Mat4*)>(PC::kDmyMatrixRva)(reinterpret_cast<void*>(beast), &dmy, &m)) return false;
    out = {m.m[3][0], m.m[3][1], m.m[3][2], 1.f}; return SN::Finite(out);
}
// One ally in one beast's mouth, as this machine shows it.
struct Haul {
    UP beast{}, ally{}; std::uint64_t beastId{}, allyId{}; U32 serial{}; Phase phase{}; Ms at{}; bool own{};     // own: this machine says where the ally is
    bool clip{}, off{}, landed{}, known{}; float fromYaw{}, turnFrom{}, turnTo{}, step{}, yaw{}, grip{}, lowGrip{}, speed{}, fast{};
    Position from{}, stepFrom{}, feetWas{}, mouthWas{}, last{}, lowFrom{}, safe{}; V vel{}, acc{}; Swing_ swing[3]{}; Limb limb{}; Ms seenAt{}, lowAt{}, settle{}, statAt{};
    Chew bite{}; float chewing{}; int bites{};   // 大狗嚼嚼嚼: the last look of it, how much of that shows, the bites that have counted
    Stage stage{}; float tense{}, shiver{}; bool lead{}, blown{}, wasDown{}; UP lord{}, trail{}, breath{}; V maw{}, muzzle{}; std::uint64_t lordId{}; Air air{}; Ms leftAt{}, downAt{};   // 蓄力发射; lead: this machine's own beast; lord: its player; blown: the blow has fallen
    bool slipped{}, roped{}, rooted{}; UP hum[2]{}; Ms humAt{};                                      // slipped: a teammate's grapple took it; roped: a hook is in it; hum: what the beast breathes in with
    bool rang{};                                                                           // it has been heard that letting go throws now
    bool cried{};                                                                          // the beast has given voice to it
    float goYaw{}, leftYaw{}, leftBack{}, leftK{}; V leftSway[3]{}; Position home{}; Foe foes[kFoes]{}; int foeCount{};                                    // left..: as it hung when it left the mouth; home: where the beast stood then
    U32 frames{}, warps{}, blind{}, saved{}; float low{99}, high{-99}, fore{99}, out{-99}, err{}; bool fell{};   // fore..out: how far ahead of the beast its mouth is
};
inline SN::Position Place(const Position& p, const V& off, float yaw) noexcept { const V o = pose::Turn(pose::AboutY(yaw + kPi), off); return {p.x - o.x, p.y - o.y, p.z - o.z, 1.f}; }
inline const V WaistAt{WaistDown[0], WaistDown[1], WaistDown[2]};
inline V Own(const V& world, float yaw) noexcept { return pose::Turn(pose::AboutY(-(yaw + kPi)), world); }           // a direction in the world -> in the character's space
inline void Report(Haul& h, Ms now, bool last) noexcept {
    if (!h.frames || (!last && now - h.statAt < 5000)) return;
    const auto d = body::Jawed(h.beast); const auto l = body::Seen(h.ally, true);
    if (!Quiet()) Log("BEAST_CARRY_FIT|ally=%p|phase=%u|frames=%u|placed=%u|err_max_cm=%.0f|mouth=%.2f..%.2f|ahead=%.2f..%.2f|blind=%u|neck_bones=%d|neck=%u/%u/%u|extra=%.0f|layer=%02x|passed=%u|body=%u/%u/%u|state=%u|seconds=%.1f|pause=%.2f", reinterpret_cast<void*>(h.ally), unsigned(h.phase), h.frames, h.warps, double(h.err * 100),
        double(h.low), double(h.high), double(h.fore), double(h.out), h.blind, d.bones, d.wrote, d.kept, d.missed, double(d.extra), body::Layer(h.ally), body::passed.load(), l.wrote, l.kept, l.missed, unsigned(Read<U8>(h.ally + kDownState)), double(Read<float>(h.ally + kSecondsLeft)), double(Read<float>(h.ally + kPause)));
    h.frames = h.warps = h.blind = 0; h.low = h.fore = 99; h.high = h.out = -99; h.err = 0; h.statAt = now;
}
inline void Free(Haul& h, UP world, const char* why) noexcept {
    if (!h.ally) return;
    if (world && SN::Resolve(world, h.allyId) == h.ally && h.off) (void)body::NoPush(h.ally, false);
    if (world && SN::Resolve(world, h.beastId) == h.beast) { const auto dog = SN::ReadActor(world, h.beast); if (dog.valid && Playing(dog.identity, kUpClip)) Stop(dog.identity); }
    TrailEnd(h.trail, world != 0); TrailEnd(h.breath, world != 0); Hush(h.hum, h.humAt); body::Keep(h.ally, h.beast, h.beastId, false, false); body::Mark(h.ally, false); body::Hide(h.ally); body::Loose(h.beast);
    if (!Quiet()) Log("BEAST_CARRY_FREE|ally=%p|why=%s|landed=%u", reinterpret_cast<void*>(h.ally), why, unsigned(h.landed));
    h = Haul{};
}
inline void Hold(Haul& h, const SN::Identity& t, const Position& p) noexcept {
    if (SN::WarpTo(t, p, Position{0, Flip(h.yaw), 0, 0}, true)) ++h.warps;
    if (body::NoPush(h.ally, true)) h.off = true;                                                  // it and the beast do not push each other; blows still reach it
    body::Keep(h.ally, h.beast, h.beastId, h.grip > 0, h.lead); h.last = p;
}
inline void Land(Haul& h, const Position& feet, Ms now) noexcept {
    (void)body::NoPush(h.ally, false); h.off = false; h.landed = true; body::Keep(h.ally, h.beast, h.beastId, false, false); body::Mark(h.ally, false); body::Hide(h.ally); h.safe = feet; h.settle = now + SettleMs;
}
// A teammate's grapple has it: the mouth lets go at once, wherever it is, and nothing here places it or brings it back any more; its own machine follows the pull (wylder-grapple AllyFlight.h).
inline void Slip(Haul& h, UP by, Ms now) noexcept {
    Log("BEAST_CARRY_HOOKED|ally=%p|by=%p|phase=%u|stage=%u|own=%u|lead=%u", reinterpret_cast<void*>(h.ally), reinterpret_cast<void*>(by), unsigned(h.phase), unsigned(h.stage), unsigned(h.own), unsigned(h.lead));
    TrailEnd(h.trail, true); TrailEnd(h.breath, true); Hush(h.hum, h.humAt); body::Loose(h.beast); Land(h, h.last, now); h.slipped = h.fell = true;
}
// ---- 蓄力发射: out of the mouth, through the air, on to the ground. Runs on by itself on every machine once it has begun.
inline V At(const Position& p) noexcept { return {p.x, p.y, p.z}; }
inline float Climb(const V& v) noexcept { return std::atan2(v.y, std::max(std::sqrt(v.x * v.x + v.z * v.z), 6.f)); }
inline void Leave(Haul& h, UP world, const Position& mouth, const Position& feet, const Launch& let, Ms at, Ms now) noexcept {
    h.leftAt = at; h.downAt = 0; h.blown = false; h.wasDown = Downed(h.ally); h.goYaw = let.yaw; h.leftYaw = h.limb.w > 0 ? h.yaw : h.fromYaw; h.leftBack = std::atan2(-h.limb.back.x, h.limb.back.y); h.leftK = h.limb.k; h.home = feet;
    for (int k = 0; k < 3; ++k) h.leftSway[k] = h.limb.sway[k];
    Begin(h.air, {feet.x, feet.y + 1.4f, feet.z}, At(mouth), feet.y, let.yaw, let.power, Probe); h.foeCount = Foes(world, h.beast, mouth, 40, h.foes); h.last = mouth; Trail(h.trail, h.air.p, let.yaw, Climb(h.air.v));
    if (now - at < 600) Cry(h.beast, true);
    Log("BEAST_LAUNCH_FLY|ally=%p|lead=%u|own=%u|power=%.2f|yaw=%.0f|up=%.2f|late_ms=%u|foes=%d|trail=%u", reinterpret_cast<void*>(h.ally), unsigned(h.lead), unsigned(h.own), double(let.power), double(let.yaw * 57.2958f), double(h.air.p.y - feet.y), unsigned(now - at), h.foeCount, unsigned(h.trail != 0));
}
// Thrown is rescued, whichever way it comes down: on the ally's own machine.
inline void Rescue(Haul& h, UP lord) noexcept { if (h.own) GnawBy(h.ally, lord, BlastGauge); }
// It has struck: the blow on the owner's machine, the rescue on the ally's own.
inline void Strike(Haul& h, UP world, const char* why) noexcept {
    h.blown = true; const Air& a = h.air; const UP lord = h.lord && SN::Resolve(world, h.lordId) == h.lord ? h.lord : 0;
    Log("BEAST_LAUNCH_STRIKE|ally=%p|why=%s|after_s=%.2f|m=%.1f|down=%.1f|speed=%.1f", reinterpret_cast<void*>(h.ally), why, double(a.t), double(Flat({a.p.x, 0, a.p.z, 1}, h.home)), double(a.top - a.p.y), double(a.fast));
    if (h.lead && SN::Resolve(world, h.beastId) == h.beast) Blast(world, h.beast, lord, a.p);
    Rescue(h, lord);
}
inline void Flight(Haul& h, UP world, const SN::Reading& ally, Ms now) noexcept {
    Air& a = h.air; const float since = now > h.leftAt ? float(now - h.leftAt) / 1000.f : 0.f;
    if (h.frames && SN::Finite(ally.point) && Dist(ally.point, h.last) > 14) {                     // the origin moved under us
        const V d = Sub(At(ally.point), At(h.last)); a.p = Add(a.p, d); a.base += d.y; a.top += d.y; a.floor += d.y; h.home = {h.home.x + d.x, h.home.y + d.y, h.home.z + d.z, 1.f};
    }
    if (!a.down && !a.lost) {
        Body foes[kFoes]; const int n = Bodies(world, h.foes, h.foeCount, foes);
        for (int i = 0; i < 600 && !a.down && !a.lost && since - a.t > 1e-4f; ++i) { Step(a, std::min(1 / 60.f, since - a.t), foes, n, Probe); if (a.hit && !h.blown) { Strike(h, world, "foe"); TrailEnd(h.trail, true); } }
        if (a.lost) { TrailEnd(h.trail, true); Log("BEAST_LAUNCH_LOST|ally=%p|after_s=%.2f", reinterpret_cast<void*>(h.ally), double(a.t)); h.yaw = h.goYaw; Hold(h, ally.identity, {h.home.x, h.home.y + .1f, h.home.z, 1.f}); Land(h, h.home, now); Rescue(h, h.lord && SN::Resolve(world, h.lordId) == h.lord ? h.lord : 0); return; }   // no ground there: back to where it was thrown from
        if (a.down) { h.downAt = h.leftAt + Ms(a.t * 1000); if (!h.blown) Strike(h, world, "ground"); TrailEnd(h.trail, true); Dust({a.p.x, a.floor, a.p.z}, h.goYaw); }
    }
    const float turn = Ramp(since, 0, .13f), u = a.down && now > h.downAt ? float(now - h.downAt) / 1000.f : 0.f; if (a.down) Slide(a, u, Probe);
    const float room = std::asin(std::clamp((a.under - .12f) / .95f, 0.f, 1.f)), climb = Climb(a.v), roll = h.leftBack * (1 - turn) - 2 * kPi * 1.6f * a.t;   // neither the head nor the feet go into the ground
    h.yaw = h.leftYaw + std::remainder(h.goYaw - h.leftYaw, 2 * kPi) * turn; Limb& l = h.limb; l.w = 1 - Ramp(u, 0, .183f); l.k = h.leftK + (.9f - h.leftK) * turn; l.sink = 1 - .7f * turn; l.pitch = std::clamp(climb * turn, -room, room) * (1 - Ramp(u, 0, .12f)); l.back = {-std::sin(roll), std::cos(roll), 0};
    for (int k = 0; k < 3; ++k) l.sway[k] = Norm(Add(Mul(h.leftSway[k], 1 - turn), {0, 0, turn}), {0, 0, 1});          // the limbs trail
    V waist = a.p; if (a.down) waist.y = a.floor + OnGround(u); const Position at = Place({waist.x, waist.y, waist.z, 1.f}, WaistAt, h.yaw);
    body::Hang(ally.identity, l); body::Mark(h.ally, true); ++h.frames; Hold(h, ally.identity, at); if (!a.down && !a.hit) Trail(h.trail, waist, h.goYaw, climb);
    const bool lies = Downed(h.ally); if (lies && !(Read<float>(h.ally + kPause) >= 1.f)) { (void)SN::SetValue(h.ally + kPause, std::bit_cast<U32>(1.f)); ++h.saved; }
    if (a.down && (u * 1000 >= FlatMs || (u > .27f && h.wasDown && !lies))) Land(h, {at.x, a.floor + .02f, at.z, 1.f}, now);   // revived by it: up it gets
}
// This frame. The mouth read here is one frame old when the ally shows up, so it is carried on by its own last step, like a rider's seat.
inline void Drive(Haul& h, UP world, const SN::Reading& ally, UP beast, Phase phase, Ms at, int side, U32 serial, bool lead, bool own, Ms now, bool chew = false, UP owner = 0, const Launch& let = {}) noexcept {   // owner: the player whose beast it is
    const auto& t = ally.identity; const Position feet = SN::CurrentPoint(beast); const float yaw = Heading(beast); if (!SN::Finite(feet) || !std::isfinite(yaw)) return;
    if (h.lowAt || h.ally != t.actor || h.allyId != t.handle || h.beast != beast || h.serial != serial) {   // lowAt: let go in a silence, and now it is told again
        Free(h, world, h.lowAt ? "again" : "new"); (void)body::Hook();
        h.beast = beast; h.beastId = Read<std::uint64_t>(beast + 8); h.ally = t.actor; h.allyId = t.handle; h.serial = serial; h.own = own; h.statAt = now; h.safe = h.feetWas = h.stepFrom = feet;
        h.from = h.last = ally.point; h.fromYaw = Heading(t.actor); if (!std::isfinite(h.fromYaw)) h.fromYaw = yaw;
        const Position waist = Place(h.from, Mul(WaistAt, -1), h.fromYaw); h.turnFrom = yaw; h.turnTo = std::atan2(waist.x - feet.x, waist.z - feet.z); h.step = Step(Flat(waist, feet)); body::Mark(h.ally, true);
        if (!Quiet()) Log("BEAST_CARRY_TAKE|ally=%p|beast=%p|phase=%u|side=%d|lead=%u|own=%u|m=%.2f|step=%.2f|turn=%.0f|up=%.2f|seconds=%.1f", reinterpret_cast<void*>(h.ally), reinterpret_cast<void*>(beast), unsigned(phase), side, unsigned(lead), unsigned(own),
            double(Flat(waist, feet)), double(h.step), double(std::remainder(h.turnTo - yaw, 2 * kPi) * 57.2958f), double(h.from.y - feet.y), double(Read<float>(h.ally + kSecondsLeft)));
    }
    if (h.slipped) return;
    h.lead = lead; h.lord = owner; h.lordId = owner ? Read<std::uint64_t>(owner + 8) : 0;
    if (h.phase != phase || h.stage != let.stage) { h.phase = phase; h.stage = let.stage; h.at = at; h.clip = false; h.bites = now - at < 1000 ? 0 : Bites(now - at); }   // heard of late: what was bitten before does not count again
    const float ms = float(now - h.at), dt = h.seenAt && now > h.seenAt ? float(now - h.seenAt) / 1000.f : 0.f; const auto dog = SN::ReadActor(world, beast); const Course c = At(phase, ms);
    // the bow
    const U32 clip = phase == Phase::Up ? kUpClip : phase == Phase::Down ? kDownClip : 0;
    if (dog.valid && clip && !h.clip && ms < 400) { h.clip = Play(dog.identity, clip, false); if (h.clip || ms > 300) if (!Quiet()) Log("BEAST_CARRY_CLIP|id=%u|playing=%u|known=%u|after_ms=%.0f", clip, unsigned(h.clip), unsigned(Has(dog.identity, clip)), double(ms)); if (!h.clip && ms > 300) h.clip = true; }
    if (dog.valid && phase == Phase::Hold && Playing(dog.identity, kUpClip)) Stop(dog.identity);
    // its owner's machine turns it to the ally and lets it step until the jaws come down on the waist
    if (lead && dog.valid && phase == Phase::Up && ms < 700 && Flat(feet, h.stepFrom) < 6) {
        alignas(16) Position face{0, Flip(h.turnFrom + std::remainder(h.turnTo - h.turnFrom, 2 * kPi) * Ramp(ms, 0, TurnMs(std::remainder(h.turnTo - h.turnFrom, 2 * kPi)))), 0, 0}; const float u = h.step * Ramp(ms, 100, 650);
        if (std::fabs(h.step) > .05f) (void)SN::WarpTo(dog.identity, {h.stepFrom.x + std::sin(h.turnTo) * u, feet.y, h.stepFrom.z + std::cos(h.turnTo) * u, 1.f}, face, true);
        else Fn<void(__fastcall*)(UP, const Position*)>(kFaceRva)(beast, &face);
    }
    if (dt > 0 && dt < .25f) { const float v = Flat(feet, h.feetWas) / dt; if (v < 60) h.speed += (v - h.speed) * std::min(1.f, dt / .15f); h.fast = std::clamp(h.fast + (h.speed > 7.5f ? dt / .4f : -dt / .5f), 0.f, 1.f); }
    // 蓄力发射: the charge grows with the key, goes back when it is given up, and stays as it was while the neck whips out
    if (h.stage == Stage::Charge) { h.tense = std::max(h.tense, std::min(1.f, ms / float(ChargeMs))); h.shiver = Shiver(h.tense, ms); }
    else { if (h.stage == Stage::None) h.tense = std::max(0.f, h.tense - dt / .3f); h.shiver *= std::max(0.f, 1 - dt / .04f); }
    const Rear rear = Rearing(h.tense, h.stage == Stage::Fly ? ms : -1.f);
    chew = chew && phase == Phase::Hold && h.stage == Stage::None; h.chewing = std::clamp(h.chewing + (chew ? dt : -dt) / .12f, 0.f, 1.f); if (chew) h.bite = Chewing(now - h.at);
    const Chew bite = Part(h.bite, Smooth(h.chewing));
    h.feetWas = feet; if (dog.valid) body::Jaws(dog.identity, Neck{c.lift, Smooth(h.fast), (phase == Phase::Hold ? rear.jaw : c.jaw) + bite.jaw + .75f * h.shiver, phase == Phase::Hold ? rear.jaws : c.jaws, bite.nod, bite.shake + h.shiver, bite.roll + .7f * h.shiver, rear.off,
        {rear.more[0], rear.more[1], rear.more[2], rear.more[3], rear.more[4], rear.more[5], rear.more[6]}});
    if (const int n = phase == Phase::Hold && h.stage == Stage::None ? Bites(now - h.at) : 0; n > h.bites) {   // its teeth close: each side does its own part
        const int more = std::min(n - h.bites, 6); h.bites = n; if (chew && own) Gnaw(h.ally, owner, more); if (chew && lead) { Mend(beast, more, "beast"); Mend(owner, more, "owner"); }
    }
    // where the mouth is and how it moves
    const V ahead{std::sin(yaw), 0, std::cos(yaw)}; Position mouth{}, nose{}; const bool seen = Point(beast, 306, mouth) && Point(beast, 307, nose) && Dist(mouth, feet) < 8;
    if (!seen) { ++h.blind; mouth = {feet.x + ahead.x * 1.14f, feet.y + 1.49f, feet.z + ahead.z * 1.14f, 1.f}; nose = {mouth.x, mouth.y - .5f, mouth.z, 1.f}; }
    Position next = mouth;
    if (h.known && dt > 0 && dt < .1f && Dist(mouth, h.mouthWas) < 1.5f) {
        const V was = h.vel, v{(mouth.x - h.mouthWas.x) / dt, (mouth.y - h.mouthWas.y) / dt, (mouth.z - h.mouthWas.z) / dt}; h.vel = Add(was, Mul(Sub(v, was), std::min(1.f, dt / .05f)));
        h.acc = Add(h.acc, Mul(Sub(Mul(Sub(h.vel, was), 1 / dt), h.acc), std::min(1.f, dt / .07f))); next = {mouth.x * 2 - h.mouthWas.x, mouth.y * 2 - h.mouthWas.y, mouth.z * 2 - h.mouthWas.z, 1.f};
    } else h.vel = h.acc = V{};
    h.mouthWas = mouth; h.known = true; h.seenAt = now; if (dt < .25f) Swings(h.swing, Pull(h.acc, h.vel), dt);
    if (h.landed) return;
    if (h.stage != Stage::Fly) h.cried = false; else if (!h.cried && ms >= float(CryMs)) { h.cried = true; if (ms < 600) Cry(beast, false); }
    if (h.stage == Stage::Fly && !h.air.on && ms >= float(SpitMs)) { Report(h, now, true); Leave(h, world, next, feet, let, h.at + SpitMs, now); }
    if (phase == Phase::Hold && h.stage == Stage::Charge) Hum(h.hum, h.humAt, beast, now); else if (h.humAt) Hush(h.hum, h.humAt);
    if (h.stage != Stage::Charge) h.rang = false; else if (!h.rang && ms >= float(LeastMs)) { h.rang = true; if (ms < LeastMs + 400.f) Ring(beast); }
    if (const bool firm = phase == Phase::Hold && (h.stage == Stage::Charge || (h.stage == Stage::Fly && !h.air.on)); firm || h.rooted) body::Plant(beast, h.rooted = firm, now);   // it stands until the ally has left the mouth
    // the air it draws in: from the first moment of the charge until the ally leaves the mouth. A tenth of a second behind the mouth, so that the neck's shiver does not tear the strands
    if (phase == Phase::Hold && (h.stage == Stage::Charge || h.stage == Stage::Fly) && !h.air.on) {
        const float k = h.breath && dt < .25f ? 1 - std::exp(-dt / .1f) : 1.f; h.maw = Add(h.maw, Mul(Sub(At(mouth), h.maw), k)); h.muzzle = Add(h.muzzle, Mul(Sub(Norm(Sub(At(nose), At(mouth)), {0, -1, 0}), h.muzzle), k)); Breath(h.breath, h.maw, h.muzzle);
    } else TrailEnd(h.breath, true);
    if (h.air.on) { Flight(h, world, ally, now); return; }
    // the ally: from where it lay to under the mouth, up with it, and down again
    const float across = Across(yaw, side); h.grip = c.grip;                                                  // the way round is picked for where the beast will end up facing: while it turns, across would pass the half turn and flip
    h.yaw = phase == Phase::Up ? h.fromYaw + (std::remainder(Across(h.turnTo, side) - h.fromYaw, 2 * kPi) + std::remainder(yaw - h.turnTo, 2 * kPi)) * Ramp(ms, 0, 700) : across;
    Position ground = Place({feet.x + ahead.x * BiteAhead, feet.y, feet.z + ahead.z * BiteAhead, 1.f}, {WaistAt.x, 0, WaistAt.z}, h.yaw); ground.y = phase == Phase::Up ? h.from.y : feet.y + .05f;
    if (Dist(h.from, ground) > 14) { h.from = ground; h.stepFrom = feet; }                          // the origin moved under us
    if (bite.slip != 0) { const V in = Norm({mouth.x - nose.x, mouth.y - nose.y, mouth.z - nose.z}); next = {next.x + in.x * bite.slip, next.y + in.y * bite.slip, next.z + in.z * bite.slip, 1.f}; }
    const Position hung = Place(next, WaistAt, h.yaw);
    h.limb.w = c.grip; h.limb.k = std::clamp((mouth.y - feet.y - .3f) / .85f, 0.f, 1.f); h.limb.back = Own({mouth.x - nose.x, mouth.y - nose.y, mouth.z - nose.z}, h.yaw);
    for (int k = 0; k < 3; ++k) h.limb.sway[k] = Own(Norm(h.swing[k].at, {0, -1, 0}), h.yaw);
    body::Hang(t, h.limb); body::Mark(h.ally, true);                                              // every frame: another beast may just have let go of it
    if (c.grip >= 1) { h.err = std::max(h.err, Dist(ally.point, h.last)); h.low = std::min(h.low, mouth.y - feet.y); h.high = std::max(h.high, mouth.y - feet.y); const float m = (mouth.x - feet.x) * ahead.x + (mouth.z - feet.z) * ahead.z; h.fore = std::min(h.fore, m); h.out = std::max(h.out, m); }
    ++h.frames; Hold(h, t, Mix(Mix(h.from, ground, c.slide), hung, c.grip));
    if (Downed(h.ally) && !(Read<float>(h.ally + kPause) >= 1.f)) { (void)SN::SetValue(h.ally + kPause, std::bit_cast<U32>(1.f)); ++h.saved; }
    if (phase == Phase::Down && ms >= float(FreeMs)) { Report(h, now, true); Land(h, feet, now); }
    Report(h, now, false);
}
// It is over: put down already, or the beast is gone, or the ally got up in the mouth. Then it comes down to the beast's feet by itself.
inline void Finish(Haul& h, UP world, const char* why, Ms now) noexcept {
    if (!h.ally) return;
    const auto ally = SN::ReadActor(world, h.ally); if (!ally.valid || ally.identity.handle != h.allyId) { Free(h, 0, "ally_gone"); return; }
    if (h.humAt) Hush(h.hum, h.humAt);
    if (h.air.on && !h.landed) { TrailEnd(h.breath, true); body::Loose(h.beast); Flight(h, world, ally, now); return; }   // on its way: whatever became of the beast, it comes down by itself
    if (!h.landed) {
        if (!h.lowAt) { Report(h, now, true); h.lowAt = now; h.lowGrip = h.grip; h.lowFrom = h.last; body::Loose(h.beast); if (!Quiet()) Log("BEAST_CARRY_LOWER|ally=%p|why=%s|from_up=%.2f|state=%u", reinterpret_cast<void*>(h.ally), why, double(h.last.y - h.feetWas.y), unsigned(Read<U8>(h.ally + kDownState))); }
        if (Dist(ally.point, h.lowFrom) > 14) { Land(h, ally.point, now); return; }                   // the origin moved under us
        const float u = Ramp(float(now - h.lowAt), 0, float(LowerMs)); h.limb.w = h.lowGrip * (1 - u); body::Hang(ally.identity, h.limb);
        const float floor_ = std::min(h.lowFrom.y, h.feetWas.y + .05f); Hold(h, ally.identity, {h.lowFrom.x, h.lowFrom.y + (floor_ - h.lowFrom.y) * u, h.lowFrom.z, 1.f}); if (u >= 1) Land(h, h.feetWas, now); return;
    }
    // Its own machine keeps an eye on it: put down over an edge or into a wall it falls, and then it is brought to where the beast stood.
    if (h.own && !h.fell && ally.point.y < h.safe.y - 4 && Flat(ally.point, h.safe) < 25) { h.fell = SN::WarpTo(ally.identity, {h.safe.x, h.safe.y + .3f, h.safe.z, 1.f}, Position{0, Flip(h.yaw), 0, 0}, true); Log("BEAST_CARRY_FELL|down=%.1f|back=%u", double(h.safe.y - ally.point.y), unsigned(h.fell)); }
    if (now >= h.settle) Free(h, world, why);
}
inline const char* Name(Why w) noexcept { static const char* const n[] = {"-", "key", "risen", "gone", "beast", "taken", "travel"}; return U8(w) < 7 ? n[U8(w)] : "?"; }
}   // namespace carry
