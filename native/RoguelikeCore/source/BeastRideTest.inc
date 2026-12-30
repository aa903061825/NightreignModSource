// 单人测试场景 (ELDENNR_BEAST_RIDE_TEST only, never in a released Core), in the training ground. One machine, no friends:
//   大狗在场  with the player in human form a c0010 waits by the sparring dummy: tap interact next to it; once the player sits it runs
//             circles for 16 s, rests 6 s and goes again
//   队友上车  with the player changed into the beast two characters appear and get on by the same rules and the same placing
//             code as a real teammate's copy; the rear one gets off once and comes back. Both turn to the
//             (only while the player holds 兽背同行, like a real teammate)
//   倒地队友  a third one lies in front of the beast, to be taken in the mouth. The F6 rescue target is taken as well
//             sparring dummy every few seconds and strike or cast there: what a friend's rider looks like on your screen
// The transport is left out: messages are handed over directly. Included by BeastRide.inc inside namespace beast_ride.
namespace trial {
namespace TG = ::training_ground;
inline constexpr Id kDog = 2, kFake = 3, kPrey = 5; inline constexpr U32 kLieClip = 18300u;
inline constexpr U32 kDogNpc = 100000u, kRunClip = 2100u, kFakeNpc = 1263500u, kProtect = 1263641u, kSpirit = 295000u;
inline constexpr U32 kHero[2] = {50000u, 50400u};   // 王狼合体: both hold a weapon that a jaw can carry (50500 has claws)
inline constexpr float kRing = 7.f;
// NpcParam 100000 carries 707100 ("this is a changed player"). With it c9997.hks reads the owner's ult gauge and health every frame;
// a beast without an owner reads 0 for both, so it plays the leaving animation over and over: it fades out and cannot be steered.
inline constexpr U32 kChanged = 707100u, kIdleClip = 0u;
struct Unit { UP chr{}; std::uint64_t handle{}; Ms born{}; };
struct Fake { Unit u{}; Rider rider{}; Rig rig{}; Ms askAt{}; bool left{}; Kind said{}; Ms nextAt{}, fightAt{}; Position goal{}; bool struck{}; U32 strikes{}; };
inline constexpr U32 kMoves[2][2] = {{23030000u, 23030010u}, {404045000u, 404045000u}};   // front: two swings; rear: a spell
struct Beast { Unit u{}; Owner own{}; Position center{}; int phase{}; Ms at{}; float yaw{}; bool running{}; U32 replays{}, tamed{}, told{}, homes{}; Ms wake{}, tellAt{}, stuckAt{}; Position wall{}, was{}; bool walled{}; };
inline Fake fakes[2]{}; inline Beast dog{}; inline shelter::Ledger dogBook{}; inline Unit lying{}, real{}, prey{}; inline Ms preyTry{}, lookAt{}; inline U32 lies{};   // lying: the made one, real: the F6 one, prey: the one that is on offer
inline Ms upAt{}, downAt{}, stepAt{}, dogTry{}; inline U32 number{};

inline UP Alive(const Unit& u) noexcept { return u.chr && SN::Resolve(s.world, u.handle) == u.chr ? u.chr : 0; }
inline UP Dog() noexcept { const UP chr = Alive(dog.u); return chr && Clock() - dog.u.born > 800 ? chr : 0; }
inline UP Prey() noexcept { return Alive(prey); }
inline void King(Ms now) noexcept; inline bool KingWalk(const SN::Reading& r, Ms now, float dt) noexcept;   // 王狼合体: BeastKingTest.inc
inline void DropPrey(UP world, const char* why) noexcept {
    if (lying.chr) Log("BEAST_CARRY_TEST_GONE|why=%s|deleted=%u", why, unsigned(world && SN::Delete(world, lying.chr, lying.handle)));
    lying = real = prey = Unit{}; lies = 0;
}
inline void DropDog(UP world, const char* why) noexcept {
    if (dog.u.chr) Log("BEAST_RIDE_TEST_DOG_GONE|why=%s|deleted=%u", why, unsigned(world && ::relic_sys::blaidd::Delete(world, dog.u.chr, dog.u.handle)));
    dog = Beast{};
}
inline void DropFakes(UP world, const char* why) noexcept {
    for (auto& f : fakes) {
        if (f.u.chr) { Release(f.rig, world, why); Log("BEAST_RIDE_TEST_MATE_GONE|why=%s|deleted=%u", why, unsigned(world && SN::Delete(world, f.u.chr, f.u.handle))); }
        const U32 serial = f.rider.serial; f = Fake{}; f.rider.serial = serial;
    }
}
inline void Reset(UP world) noexcept { DropFakes(world, "reset"); DropPrey(world, "reset"); DropDog(world, "reset"); upAt = downAt = stepAt = dogTry = 0; }

inline bool SpawnFake(int i, const Position& at, float yaw, Ms now) noexcept {   // i = 2: the one that lies there
    const U32 map = SN::Map(), hero = kHero[i & 1]; if (!map || map == 0xffffffffu) return false;
    alignas(16) U8 init[SN::InitBytes]; SN::Fill(init, kFakeNpc, kFakeNpc, hero, map, at, Flip(yaw));
    const UP chr = SN::Create(s.world, init); UP held{};
    if (!chr || chr == s.me || Read<UP>(chr) != imageBase + SN::PlayerVtable || !SN::Detach(chr, held)) {
        Log("BEAST_RIDE_TEST_MATE_FAIL|i=%d|chr=%p", i, reinterpret_cast<void*>(chr));
        if (chr && chr != s.me) (void)SN::Delete(s.world, chr, Read<std::uint64_t>(chr + 8));
        return false;
    }
    if (i == 2) lying = {chr, Read<std::uint64_t>(chr + 8), now}; else { auto& f = fakes[i]; f.u = {chr, Read<std::uint64_t>(chr + 8), now}; f.askAt = now + 700 + Ms(i) * 700; f.left = false; }
    SN::ApplyHere(chr, kProtect); (void)SN::RemoveEffect(chr, kSpirit);
    const auto r = SN::ReadActor(s.world, chr); if (r.valid && r.aiKnown && r.aiEnabled) (void)SN::Ai(r.identity, false);
    Log("BEAST_RIDE_TEST_MATE|i=%d|chr=%p|hero=%u|valid=%u", i, reinterpret_cast<void*>(chr), hero, unsigned(r.valid)); return true;
}
inline void Tame(Ms now) noexcept {
    const UP chr = Alive(dog.u); if (!chr) return;
    if (SN::HasEffect(chr, kChanged)) { const bool gone = SN::RemoveEffect(chr, kChanged); if (++dog.tamed <= 5) Log("BEAST_RIDE_TEST_DOG_TAME|n=%u|ms=%u|removed=%u", dog.tamed, unsigned(now - dog.u.born), unsigned(gone)); }
    // It may have begun to leave before the effect was gone: stand it up again, which also restores its opacity.
    const auto r = SN::ReadActor(s.world, chr); if (!r.valid) return;
    if (dog.wake) { if (now - dog.wake > 500) { if (Playing(r.identity, kIdleClip)) Stop(r.identity); dog.wake = 0; } return; }
    if (dog.phase == 0 && !dog.running && now - dog.u.born > 300 && now - dog.u.born < 800 && Has(r.identity, kIdleClip)) {
        const bool up = Play(r.identity, kIdleClip, true); dog.wake = now; Log("BEAST_RIDE_TEST_DOG_WAKE|idle=%u|tamed=%u", unsigned(up), dog.tamed);
    }
}
inline bool SpawnDog(const SN::Reading& me, Ms now) noexcept {
    const auto spot = TG::DummySpot(s.world, me.point); if (!spot.found || spot.d > 45) return false;
    const U32 map = SN::Map(); if (!map || map == 0xffffffffu || !::relic_sys::blaidd::NpcRow(int(kDogNpc))) return false;
    float x = me.point.x - spot.at.x, z = me.point.z - spot.at.z; const float d = std::sqrt(x * x + z * z); if (d < .5f) { x = 1; z = 0; } else { x /= d; z /= d; }
    const Position at{spot.at.x + x * kRing, spot.at.y + .2f, spot.at.z + z * kRing, 1.f}; const float yaw = std::atan2(-z, x);   // along the ring
    const ::training_catalog::Enemy e{10u, kDogNpc, kDogNpc, {}};
    int count = 1; const bool placed = ::relic_sys::blaidd::PartSafe(s.me, count);
    alignas(16) U8 init[SN::InitBytes]; TG::Fill(init, e, map, at, Flip(yaw), placed ? s.me : 0);
    const UP chr = ::sinner_share::SoloCreate(s.world, init, 900000u + ++number); UP held{};
    const bool shape = chr && chr != s.me && Read<UP>(chr) == imageBase + SN::EnemyVtable;
    if (!shape || !(placed || SN::Detach(chr, held))) {
        Log("BEAST_RIDE_TEST_DOG_FAIL|chr=%p|shape=%u", reinterpret_cast<void*>(chr), unsigned(shape));
        if (chr && chr != s.me) (void)::relic_sys::blaidd::Delete(s.world, chr, Read<std::uint64_t>(chr + 8));
        return false;
    }
    dog = Beast{}; dog.u = {chr, Read<std::uint64_t>(chr + 8), now}; dog.center = spot.at; dog.yaw = yaw; dog.at = now; Tame(now);
    const auto r = SN::ReadActor(s.world, chr); if (r.valid && r.aiKnown) (void)SN::Ai(r.identity, false);
    Position a{}; const bool seat = Seat(chr, 0, a);
    Log("BEAST_RIDE_TEST_DOG|chr=%p|valid=%u|enabled=%02x|flags=%02x|run_clip=%u|seat=%u|module=%u|at=%.1f,%.1f,%.1f", reinterpret_cast<void*>(chr), unsigned(r.valid), unsigned(Read<U8>(chr + 0x1f2)), unsigned(Read<U8>(chr + 0x1f8)),
        unsigned(r.valid && Has(r.identity, kRunClip)), unsigned(seat), unsigned(Module(chr) != 0), double(at.x), double(at.y), double(at.z));
    return true;
}
// The nearest wall round the dummy that a rider is held away from: met at the height of the beast's chest and of the rider.
inline bool FindWall(const Position& c, Position& out) noexcept {
    const safety::Map map(s.me); float best = 26.f; bool found = false;
    for (int i = 0; i < 32; ++i) {
        const float a = float(i) * 2 * kPi / 32, dx = std::sin(a), dz = std::cos(a); float t{}, up{}, far_ = 0; bool ok = true;
        for (const float h : {1.f, 2.4f, 3.4f}) { const float reach = 27.f; if (!map.Ray({c.x, c.y + h, c.z, 1}, {c.x + dx * reach, c.y + h, c.z + dz * reach, 1}, t, up) || t < 0 || std::fabs(up) > .3f) { ok = false; break; } far_ = std::max(far_, t * reach); if (t * reach < 4) { ok = false; break; } }
        if (ok && far_ < best) { best = far_; out = {c.x + dx * far_, c.y, c.z + dz * far_, 1}; found = true; }
    }
    Log("BEAST_RIDE_TEST_WALL|found=%u|m=%.1f|at=%.1f,%.1f", unsigned(found), double(best), double(out.x - c.x), double(out.z - c.z)); return found;
}
inline void Walk(Ms now, float dt) noexcept {
    const UP chr = Dog(); if (!chr) return;
    const auto r = SN::ReadActor(s.world, chr); if (!r.valid) return;
    if (r.aiKnown && r.aiEnabled) (void)SN::Ai(r.identity, false);
    if (!r.hp) { DropDog(s.world, "dead"); return; }
    // the origin moves now and then: the ring goes by where the dummy stands now, not by where it stood when the dog came
    if (const auto spot = TG::DummySpot(s.world, r.point); spot.found) dog.center = spot.at;
    const float away = Flat(r.point, dog.center);
    if (dog.phase == 1 && now >= dog.tellAt && dog.told < 80) {
        dog.tellAt = now + 500; ++dog.told;
        Log("BEAST_RIDE_TEST_DOG_AT|rel=%.1f,%.1f,%.1f|d=%.1f|yaw=%.0f|center=%.1f,%.1f|rider=%.1f,%.1f", double(r.point.x - dog.center.x), double(r.point.y - dog.center.y), double(r.point.z - dog.center.z), double(away),
            double(Heading(chr) * 57.2958f), double(dog.center.x), double(dog.center.z), double(SN::CurrentPoint(s.me).x - dog.center.x), double(SN::CurrentPoint(s.me).z - dog.center.z));
    }
    if (r.point.y < dog.center.y - 5 || away > (dog.phase >= 3 ? 29.f : 12.f)) {
        if (++dog.homes <= 10) Log("BEAST_RIDE_TEST_DOG_HOME|n=%u|rel=%.1f,%.1f,%.1f|phase=%d", dog.homes, double(r.point.x - dog.center.x), double(r.point.y - dog.center.y), double(r.point.z - dog.center.z), dog.phase);
        const Position home{dog.center.x + kRing, dog.center.y + .3f, dog.center.z, 1.f}; (void)SN::WarpTo(r.identity, home, Position{0, 0, 0, 0}); return;
    }
    if (KingWalk(r, now, dt)) return;
    const bool sits = s.rider.kind == Kind::Seated && s.rider.beast == kDog;
    if (dog.phase == 0 && sits && now - s.rider.at > 1500) { dog.phase = 1; dog.at = now; dog.replays = 0; }
    else if (dog.phase == 1 && sits && now - dog.at > 2000 && !dog.walled) { dog.walled = true; if (FindWall(dog.center, dog.wall)) { dog.phase = 3; dog.at = dog.stuckAt = now; dog.was = r.point; } }
    else if (dog.phase == 3 && !sits) { dog.phase = 2; dog.at = now; Stop(r.identity); dog.running = false; dog.walled = false; }
    else if (dog.phase == 3) {
        if (Flat(r.point, dog.was) > .15f) { dog.was = r.point; dog.stuckAt = now; }
        if (now - dog.stuckAt > 350 || now - dog.at > 7000) { dog.phase = 4; dog.at = now; Stop(r.identity); dog.running = false; Log("BEAST_RIDE_TEST_AT_WALL|m=%.2f|rider=%.2f|back=%.2f", double(Flat(r.point, dog.wall)), double(Flat(SN::CurrentPoint(s.me), r.point)), double(s.rig.back)); }
    }
    else if (dog.phase == 4 && now - dog.at > 6000) { DropDog(s.world, "change_ends"); return; }
    else if (dog.phase == 1 && (!sits || now - dog.at > 16000)) { dog.phase = 2; dog.at = now; Stop(r.identity); dog.running = false; }
    else if (dog.phase == 2 && now - dog.at > (sits ? 6000u : 1500u)) { dog.phase = 0; dog.at = now; }
    if (dog.phase != 1 && dog.phase != 3) return;
    if (!dog.running || !Playing(r.identity, kRunClip)) {
        if (dog.running && ++dog.replays <= 5) Log("BEAST_RIDE_TEST_DOG_REPLAY|n=%u", dog.replays);
        dog.running = Play(r.identity, kRunClip, true); if (!dog.running) { Log("BEAST_RIDE_TEST_DOG_NO_RUN"); dog.phase = 2; dog.at = now; return; }
    }
    const float x = r.point.x - dog.center.x, z = r.point.z - dog.center.z, d = std::max(.5f, std::sqrt(x * x + z * z)), back = std::clamp((d - kRing) * .35f, -1.f, 1.f);
    const float way = (now - dog.at) / 4000 % 2 ? -1.f : 1.f;                          // about face every 4 s, as sharp as a player steers it
    const float want = dog.phase == 3 ? std::atan2(dog.wall.x - r.point.x, dog.wall.z - r.point.z) : std::atan2(way * -z / d - x / d * back, way * x / d - z / d * back); float turn = std::remainder(want - Heading(chr), 2 * kPi);
    turn = std::clamp(turn, -9 * dt, 9 * dt); alignas(16) Position face{0, Flip(Heading(chr) + turn), 0, 0};
    Fn<void(__fastcall*)(UP, const Position*)>(kFaceRva)(chr, &face);
}
// What the made-up friend does up there: 2.2 s of its own moves every 7 s, facing the sparring dummy.
inline Order Show(Fake& f, int i, const SN::Reading& r, Ms now) noexcept {
    Order o{}; if (f.rider.kind != Kind::Seated || !s.beast || king::Reigns()) { f.nextAt = f.fightAt = 0; return o; }
    if (!f.nextAt) f.nextAt = now + 2000 + Ms(i) * 1200;
    if (now >= f.nextAt) {
        const auto spot = TG::DummySpot(s.world, r.point); const float yaw = Heading(s.beast);
        f.goal = spot.found && spot.d < 45 ? spot.at : Position{r.point.x + std::cos(yaw) * 5, r.point.y, r.point.z - std::sin(yaw) * 5, 1.f}; f.fightAt = now; f.nextAt = now + 7000; f.struck = false;
    }
    if (!f.fightAt || now - f.fightAt > 2200) return o;
    o.fight = o.aimed = o.steady = true; o.turn = std::remainder(std::atan2(f.goal.x - r.point.x, f.goal.z - r.point.z) - Heading(s.beast), 2 * kPi);
    if (!f.struck && f.rig.fight.on && now - f.fightAt > 400) {
        const U32 id = kMoves[i][f.strikes++ & 1]; f.struck = true; const bool known = Has(r.identity, id), played = known && Play(r.identity, id, false);
        if (f.strikes <= 4) Log("BEAST_RIDE_TEST_MATE_STRIKE|i=%d|move=%u|known=%u|played=%u|turn=%.0f", i, id, unsigned(known), unsigned(played), double(o.turn * 57.2958f));
    }
    return o;
}
inline void Mates(Ms now) noexcept {
    for (int i = 0; i < 2; ++i) {
        auto& f = fakes[i]; const UP chr = Alive(f.u); if (!chr) continue;
        const auto r = SN::ReadActor(s.world, chr); if (!r.valid) continue;
        if (r.aiKnown && r.aiEnabled) (void)SN::Ai(r.identity, false);
        const Id id = kFake + Id(i);
        if (s.open && f.rider.kind == Kind::None && f.askAt && now >= f.askAt) {
            const Position p = SN::CurrentPoint(s.beast); const Around a = From(p, Heading(s.beast), r.point);
            if (Flat(p, r.point) <= ReachM + 1 && f.rider.Ask(s.self, i, a.right > 0 ? 1 : 0, now)) f.askAt = 0;
        }
        if (i == 1 && !f.left && !king::Reigns() && now - f.rider.at > 40000 && f.rider.kind == Kind::Seated && now - f.rider.at > 12000) { f.left = true; f.rider.Leave(Why::Key, f.rider.side, now); f.askAt = now + 2500; }
        if (f.rider.kind != Kind::None) { s.own.Take(id, f.rider.Message(), s.self, s.open, now); f.rider.Take(s.self, s.own.List(), id, now); }
        f.rider.Tick(s.beast != 0, r.hp != 0, f.rig.knocked, now);
        if (f.rider.kind != f.said) { Log("BEAST_RIDE_TEST_MATE_STATE|i=%d|%u->%u|why=%s|seat=%u", i, unsigned(f.said), unsigned(f.rider.kind), f.rider.why == Why::Key ? "key" : f.rider.why == Why::BeastGone ? "beast_gone" : "other", unsigned(f.rider.seat)); f.said = f.rider.kind; }
        const bool off = f.rider.kind == Kind::Off && f.rider.why == Why::Key;
        if (s.beast && (f.rider.Riding() || off)) { if (!Drive(f.rig, s.world, r, f.rider.serial, f.rider.seat, f.rider.side, off, s.beast, now, off ? Order{} : Show(f, i, r, now))) f.rider.Leave(Why::BeastGone, f.rider.side, now); }
        else if (f.rig.chr) { Stats(f.rig, now, true); Release(f.rig, s.world, "mate_off"); }
    }
}
// F6's rescue target: a player character that is down and is neither this player nor on the roster.
inline void LookForReal(Ms now) noexcept {
    if (now - lookAt < 500) return; lookAt = now; if (Alive(real) && carry::Downed(real.chr)) return; real = Unit{};
    __try {
        for (U32 g = 0; g < TG::kChrSetGroups && !real.chr; ++g) {
            const UP set = Read<UP>(s.world + TG::kChrSets + g * 8), vt = set ? Read<UP>(set) : 0; if (!vt || (vt != imageBase + TG::kChrSetVt && vt != imageBase + TG::kOpenFieldChrSetVt)) continue;
            const U32 n = Read<U32>(set + 0x10); const UP table = Read<UP>(set + 0x18); if (!table || n > 4096) continue;
            for (U32 i = 0; i < n; ++i) {
                const UP chr = Read<UP>(table + UP(i) * 16); if (!chr || chr == s.me || chr == lying.chr || !carry::Downed(chr)) continue;
                bool mate{}; for (const auto& m : s.mates) mate |= m.chr == chr; if (!mate) { real = {chr, Read<std::uint64_t>(chr + 8), now}; Log("BEAST_CARRY_TEST_REAL|chr=%p|seconds=%.1f", reinterpret_cast<void*>(chr), double(Read<float>(chr + carry::kSecondsLeft))); break; }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { real = Unit{}; }
}
inline void Lie(Ms now) noexcept {
    LookForReal(now); if (!(s.keep.Up() && Alive(prey))) prey = Alive(real) ? real : lying;
    const UP chr = Alive(lying); if (!chr || now - lying.born < 300) return; const auto r = SN::ReadActor(s.world, chr); if (!r.valid) return;
    if (r.aiKnown && r.aiEnabled) (void)SN::Ai(r.identity, false);
    if (!Playing(r.identity, kLieClip) && lies < 50) { ++lies; const bool on = Play(r.identity, kLieClip, true); if (lies <= 3) Log("BEAST_CARRY_TEST_LIE|n=%u|known=%u|playing=%u", lies, unsigned(Has(r.identity, kLieClip)), unsigned(on)); }
}
inline void Step(const SN::Reading& me, Ms now) noexcept {
    const float dt = stepAt && now > stepAt ? std::min(float(now - stepAt) / 1000.f, .1f) : 0.f; stepAt = now;
    if (!TG::Inside()) { if (const UP chr = Dog()) { const Position p = SN::CurrentPoint(chr); Log("BEAST_RIDE_TEST_LEFT|dog=%.1f,%.1f,%.1f|me=%.1f,%.1f,%.1f|center=%.1f,%.1f", double(p.x), double(p.y), double(p.z), double(me.point.x), double(me.point.y), double(me.point.z), double(dog.center.x), double(dog.center.z)); }
        if (dog.u.chr) DropDog(s.world, "outside"); if (fakes[0].u.chr || fakes[1].u.chr) DropFakes(s.world, "outside"); if (lying.chr || real.chr) DropPrey(s.world, "outside"); upAt = downAt = 0; return; }
    if (s.beast) {
        downAt = 0; if (!upAt) upAt = now;
        if (dog.u.chr) DropDog(s.world, "player_changed");
        if (now - upAt > 900 && !lying.chr && now >= preyTry) {
            preyTry = now + 3000; const Position p = SN::CurrentPoint(s.beast); const float yaw = Heading(s.beast), c = std::cos(yaw), n = std::sin(yaw);
            (void)SpawnFake(2, {p.x + n * 7 + c * 1.5f, p.y + .2f, p.z + c * 7 - n * 1.5f, 1.f}, yaw + 2.2f, now);
        }
        if (now - upAt > 700 && !fakes[0].u.chr && !fakes[1].u.chr && now >= dogTry) {
            dogTry = now + 3000; const Position p = SN::CurrentPoint(s.beast); const float yaw = Heading(s.beast), c = std::cos(yaw), n = std::sin(yaw);
            for (int i = 0; i < 2; ++i) { const float side = i ? 3.2f : -3.2f; (void)SpawnFake(i, {p.x + c * side, p.y + .2f, p.z - n * side, 1.f}, yaw + (i ? -kPi / 2 : kPi / 2), now); }
        }
    } else {
        upAt = 0; if (!downAt) downAt = now;
        if (now - downAt > 3000 && (fakes[0].u.chr || fakes[1].u.chr)) DropFakes(s.world, "changed_back");
        if (now - downAt > 6000 && lying.chr) DropPrey(s.world, "changed_back");
        if (!dog.u.chr && now - downAt > 4000 && now >= dogTry && me.hp) { dogTry = now + 3000; (void)SpawnDog(me, now); }
        if (dog.u.chr && !Alive(dog.u)) DropDog(0, "lost");
    }
    Mates(now); Tame(now); Walk(now, dt); Lie(now); King(now);
    const bool up = Dog() != 0;
    if (s.rider.kind != Kind::None && s.rider.beast == kDog) { dog.own.Take(s.self, s.rider.Message(), kDog, up, now); s.rider.Take(kDog, dog.own.List(), s.self, now); }
    dog.own.Tick(up, now);
    if (up && s.rider.beast == kDog && s.tally.Due(now)) if (const U32 more = (dogBook.Seat(dog.own), dogBook.Take(s.self, s.tally.Message(now)))) { const float hide = Passes(Dog()); const U32 part = shelter::Through(more, hide); Log("BEAST_SHELTER_SHARE|due=%u|passes=%.3f|part=%u|test=1", more, double(hide), part); Bear(Dog(), part, "dog"); }
}
}   // namespace trial
