// 王狼合体 for one person (ELDENNR_BEAST_RIDE_TEST only, never in a released Core), in the training ground. Included by BeastKingPlay.inc inside namespace beast_ride.
//   Player is the beast   the two made-up friends press their ultimate 4 s after they sat down: the first plays its head by itself (sweeps and breathes fire at
//                         whoever is near, spits balls at whoever is farther away), the second presses nothing, so its head goes along with the player's blows. It breathes fire with the first one, so
//                         all three heads do
//   Player sits           the trial beast can always merge: the player presses the ultimate key and has the left head. The beast stands by the targets and walks
//                         round them in turns. Its change has no end, so neither has the union: jump or roll parts
//   Targets               three training posts of the game's own (c8130..c8132) stand where the sparring dummy is: the dummy itself is there all the time, but
//                         nothing hits it until it is called up (v2: the heads' blows fell on it and did nothing)
// The shots of all of them are the player's, since only this player is real.
namespace trial {
using king::Court; using king::Hand; using king::Act;
inline king::Throne dogThrone{}; inline U32 word{}; inline Ms wantAt[2]{};
inline constexpr float kNear = 5.4f;
inline Unit posts[3]{}; inline Ms postAt{}; inline U32 postN{}; inline constexpr U32 kPosts[3][2] = {{8130u, 81300000u}, {8131u, 81310000u}, {8132u, 81320000u}};
inline void DropPosts(UP world, const char* why) noexcept { for (auto& p : posts) { if (p.chr) Log("BEAST_KING_POST_GONE|why=%s|deleted=%u", why, unsigned(world && ::relic_sys::blaidd::Delete(world, p.chr, p.handle))); p = Unit{}; } }
inline void Posts(const SN::Reading& me, Ms now) noexcept {   // one at a time, in both scenes
    if (!TG::Inside()) { if (posts[0].chr || posts[1].chr || posts[2].chr) DropPosts(s.world, "outside"); postAt = 0; return; } if (now < postAt) return; postAt = now + 1200;
    for (int i = 0; i < 3; ++i) {
        auto& p = posts[i]; if (const UP chr = Alive(p)) { const auto r = SN::ReadActor(s.world, chr); if (!r.valid || r.hp) continue; (void)::relic_sys::blaidd::Delete(s.world, chr, p.handle); Log("BEAST_KING_POST_GONE|why=dead|i=%d", i); p = Unit{}; return; }
        p = Unit{}; const auto spot = TG::DummySpot(s.world, me.point); const U32 map = SN::Map(); if (!spot.found || spot.d > 60 || !map || map == 0xffffffffu || !::relic_sys::blaidd::NpcRow(int(kPosts[i][1])) || postN >= 40) return;
        const float a = 2 * kPi * float(i) / 3; const Position at{spot.at.x + std::cos(a) * 1.7f, spot.at.y + .2f, spot.at.z + std::sin(a) * 1.7f, 1.f}; const ::training_catalog::Enemy e{kPosts[i][0], kPosts[i][1], 1u, {}};
        int count = 1; const bool placed = ::relic_sys::blaidd::PartSafe(s.me, count); alignas(16) U8 init[SN::InitBytes]; TG::Fill(init, e, map, at, std::atan2(me.point.x - at.x, me.point.z - at.z), placed ? s.me : 0);
        const UP chr = ::sinner_share::SoloCreate(s.world, init, 910000u + ++postN); UP held{}; const bool shape = chr && chr != s.me && Read<UP>(chr) == imageBase + SN::EnemyVtable, kept = shape && (placed || SN::Detach(chr, held));
        const auto r = kept ? SN::ReadActor(s.world, chr) : SN::Reading{}; Log("BEAST_KING_POST|i=%d|npc=%u|chr=%p|kept=%u|hp=%u/%u|at=%.1f,%.1f,%.1f", i, kPosts[i][1], reinterpret_cast<void*>(chr), unsigned(kept), r.hp, r.maximumHp, double(at.x), double(at.y), double(at.z));
        if (kept) p = {chr, Read<std::uint64_t>(chr + 8), now}; else if (chr && chr != s.me) (void)::relic_sys::blaidd::Delete(s.world, chr, Read<std::uint64_t>(chr + 8)); return;
    }
}
inline bool Target(const Position& from, Position& at) noexcept {   // the nearest post, else where they will be
    float d = 45; for (const auto& p : posts) if (const UP chr = Alive(p)) { const Position q = SN::CurrentPoint(chr); if (SN::Finite(q) && Flat(q, from) < d) { d = Flat(q, from); at = {q.x, q.y + 1.1f, q.z, 1.f}; } } if (d < 45) return true;
    const auto spot = TG::DummySpot(s.world, from); if (!spot.found || spot.d > 45) return false; at = {spot.at.x, spot.at.y + 1.3f, spot.at.z, 1.f}; return true;
}
inline bool Plays(const Court& c, int h, Id id, const Position& neck, Hand& x) noexcept {
    const bool friend_ = id == kFake || id == kFake + 1, lead = id == kDog && h == king::Middle; if (!friend_ && !lead) return false;
    x.mine = true; x.who = s.me; x.aimed = Target(neck, x.goal); if (lead || !x.aimed) return true; const float m = Flat(neck, x.goal); const Act& a = c.act[h];
    if (id == kFake) { x.fire = m < 7.5f && a.cd <= 0 && c.time > 7; x.hold = m < 5.5f; x.lob = m >= 5.5f && m < 22; } else { const Act& first = c.act[h == king::Left ? king::Right : king::Left]; x.fire = first.mode == king::Fire && first.t < 1; x.follow = !x.fire; }
    return true;
}
inline void King(Ms now) noexcept {
    using king::Look; using king::Phase; const auto tell = [&](Id who, Id beast, bool want) { Look l{}; l.beast = beast; l.serial = 1; l.want = want; king::Tell(who, l, ++word, now); };
    for (int i = 0; i < 2; ++i) {   // the friends' key
        const auto& f = fakes[i]; const Id id = kFake + Id(i); if (!s.beast || f.rider.kind != Kind::Seated) { wantAt[i] = 0; continue; }
        if (!wantAt[i]) wantAt[i] = now + 4000 + Ms(i) * 900; const bool on = now >= wantAt[i] && king::throne.phase != Phase::Over; if (on || king::throne.Of(id) >= 0) tell(id, s.self, on);
    }
    const bool up = Dog() != 0; if (!up) dogThrone.Rise(); if (s.rider.beast == kDog) tell(s.self, kDog, king::wish.want);
    king::Rules_(dogThrone, dog.own, kDog, up, now);
}
// While it is merged the trial beast goes its own way: still while it grows, then 5 s by the dummy, facing it, and 5 s round it.
inline bool KingWalk(const SN::Reading& r, Ms now, float dt) noexcept {
    using king::Phase; static Ms from{}; const Phase p = dogThrone.phase; if (p == Phase::None) { from = 0; return false; } const UP chr = r.identity.actor;
    if (!from) from = now; const bool round = p == Phase::Reign && (now - dogThrone.at) / 5000 % 2 == 1, near_ = Flat(r.point, dog.center) < kNear + 1.f, goes = p == Phase::Reign && (round || !near_);
    if (!goes) { if (Playing(r.identity, kRunClip)) Stop(r.identity); dog.running = false; } else if (!Playing(r.identity, kRunClip)) dog.running = Play(r.identity, kRunClip, true);
    const float x = r.point.x - dog.center.x, z = r.point.z - dog.center.z, d = std::max(.5f, std::sqrt(x * x + z * z)), back = std::clamp((d - kNear) * .5f, -1.f, 1.f);
    const float want = round ? std::atan2(-z / d - x / d * back, x / d - z / d * back) : std::atan2(-x, -z), turn = std::clamp(std::remainder(want - Heading(chr), 2 * kPi), -5 * dt, 5 * dt);
    alignas(16) Position face{0, Flip(Heading(chr) + turn), 0, 0}; Fn<void(__fastcall*)(UP, const Position*)>(kFaceRva)(chr, &face); dog.phase = 2; dog.at = now; return true;
}
}   // namespace trial
namespace king {
// Who of the others stood nearest to a blow when it was dealt: the posts by name, for the log only.
inline void Nearest(UP who, U32 blow, const Position& from) noexcept {
    static U32 said{}; if (++said > 120) return; float d[3]{-1, -1, -1}; U32 hp[3]{}; for (int i = 0; i < 3; ++i) if (const UP chr = trial::Alive(trial::posts[i])) { d[i] = Dist(SN::CurrentPoint(chr), from); const auto r = SN::ReadActor(s.world, chr); hp[i] = r.hp; }
    Log("BEAST_KING_POSTS|kind=%u|own=%u|m=%.1f,%.1f,%.1f|hp=%u,%u,%u", blow, unsigned(who == s.me), double(d[0]), double(d[1]), double(d[2]), hp[0], hp[1], hp[2]);
}
}   // namespace king
