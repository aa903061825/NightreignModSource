// Included by BeastRide.inc. Only the local rider chooses a landing spot. Peers relinquish
// the copy to normal movement replication. Never send coordinates (each peer has its own origin).
namespace safety {
inline constexpr NativeGuard guards[] = {
    // CSBehRaycastInterface: same map filter as SettleTerrain.inc and DebugMarkerControl.h.
    {0xd81490,16,{0x48,0x8b,0xc4,0x48,0x89,0x58,0x08,0x48,0x89,0x70,0x18,0x48,0x89,0x78,0x20,0x55}},
    {0xd814d8,10,{0x48,0x8b,0x05,0x49,0xcb,0xe9,0x02,0x48,0x85,0xc0}},
    {0x6e04377,16,{0x48,0x8b,0x80,0x98,0,0,0,0x48,0x8b,0x48,8,0xba,0xff,0xff,0,0}},
    // env(279) IsBeingThrown -> 490930 -> 4933e0. Even states from 2 to 8 return 2.
    {0x3f8b18,22,{0x48,0x8b,6,0x48,0x8b,0x88,0xb8,1,0,0,0x48,0x8b,0x89,0x88,0,0,0,0xe8,2,0x7e,9,0}},
    {0x490930,19,{0x48,0x83,0xec,0x28,0x48,0x8b,0x49,0x10,0xe8,0xa3,0x2a,0,0,0x83,0xf8,2,0xf,0x94,0xc0}},
    {0x4933e0,12,{0x8b,0x41,0x68,0x33,0xd2,0xff,0xc8,0x83,0xf8,7,0x77,0x21}},
    {0x493410,32,{0,0x34,0x49,0,8,0x34,0x49,0,0,0x34,0x49,0,8,0x34,0x49,0,0,0x34,0x49,0,8,0x34,0x49,0,0,0x34,0x49,0,8,0x34,0x49,0}},
    // env(202) GetReceivedDamageType. DAMAGE_TYPE_DEATH_FALLING = 6.
    {0x3f7f15,17,{0x48,0x8b,6,0x48,0x8b,0x88,0xb8,1,0,0,0x48,0x8b,0x41,8,0x8b,0x78,0x38}},
    {0x3c213f,4,{0xc6,0x43,0x6a,0}},
};
inline bool Ready() noexcept {
    static const UP bad = FirstBad(guards);
    return bad == 0;
}
inline bool Grab(UP chr) noexcept {
    const UP mods = Read<UP>(chr + 0x1b8), m = mods ? Read<UP>(mods + 0x88) : 0, state_ = m ? Read<UP>(m + 0x10) : 0;
    const U32 k = state_ ? Read<U32>(state_ + 0x68) : 0;
    if (k >= 1 && k <= 8) return !(k & 1u); // never mistake a known attacker for the victim
    if (Read<UP>(chr) != imageBase + SN::PlayerVtable) return false;
    // Fallback for a visible player layer with no live throw module state yet.
    const int a = ::sinner_invasion::AnimNewest(chr) % 1000000;
    return (a >= 70000 && a < 72000) || (a >= 400000 && a < 500000);
}
inline bool Fell(UP chr) noexcept {
    const UP mods = Read<UP>(chr + 0x1b8), m = mods ? Read<UP>(mods + 8) : 0;
    return m && Read<U32>(m + 0x38) == 6;
}
inline bool Pending(const SN::Identity& t) noexcept {
    const UP ctl = t.controller ? Read<UP>(t.controller + 0xd0) : 0;
    // 3c2120 skips the clear at 3c213f on zero time. 3c1d60 also leaves +6a set.
    // Do not clear the game's mark. An expired request cannot hold a new rider.
    return !ctl || Read<float>(ctl + 0x60) > 0 || (Read<U8>(t.actor + 0x551) & 1);
}
// The request waiting in the warp controller: +0x40 and +0x50, written by the submit 0x3c1e30.
inline void Request(UP controller, std::uint64_t (&out)[4]) noexcept {
    const UP ctl = controller ? Read<UP>(controller + 0xd0) : 0;
    for (int i = 0; i < 4; ++i) out[i] = ctl ? Read<std::uint64_t>(ctl + 0x40 + 8 * i) : 0;
}
// The seat asks for a place on every frame. Frozen time or a copy that the game updates less often leaves that request
// waiting; it is still ours. Anything else in there is a transfer of the game's.
inline bool Foreign(const SN::Identity& t, const Rig& r) noexcept {
    if (!r.sent) return Pending(t);
    const UP ctl = t.controller ? Read<UP>(t.controller + 0xd0) : 0;
    if (r.chr != t.actor || !ctl || (Read<U8>(t.actor + 0x551) & 1)) return true;
    // After Drive stored our request, a new destination also wins at zero duration.
    const float left = Read<float>(ctl + 0x60);
    if (!(left > 0) && !Read<U8>(ctl + 0x6a)) return false;
    if (left > .002f) return true;      // ours hold for a millisecond
    std::uint64_t now[4]; Request(t.controller, now);
    return std::memcmp(now, r.asked, sizeof now) != 0;
}
inline bool Gone(UP chr) noexcept {
    const UP mods = Read<UP>(chr + 0x1b8), battle = mods ? Read<UP>(mods) : 0;
    return !battle || Read<UP>(battle + 8) != chr || !Read<U32>(battle + 0x140);
}
inline bool Rebase(Rig& r, const SN::Reading& me) noexcept {
    if (!r.chr) return true;
    if (r.chr != me.identity.actor || r.handle != me.identity.handle) return false;
    const Position base = SN::Placement(r.chr); if (!SN::Finite(base)) return false;
    const auto shift = [&](Position& p) {
        p.x += base.x - r.origin.x; p.y += base.y - r.origin.y; p.z += base.z - r.origin.z;
    };
    shift(r.from); shift(r.seatWas); shift(r.beastWas); shift(r.last); shift(r.ground); r.origin = base;
    return !r.sent || Dist(me.point, r.last) < 3.5f;
}
// What a ray is stopped by is the game's own layer table (0xd99180). Layer 2 is a character on foot: the map, and also the bodies of
// every enemy whose NpcParam chrHitGroupAndNavimesh is 2, 3 or 5 (layers 0x25-0x2e, 0x39d1e0: most bosses and big enemies). With it an
// other one (0x3a05e0): the same map rows and nobody's body.
inline constexpr U32 kMapOnly = 0x15;
struct Map {
    float radius{}, height{};
    explicit Map(UP chr) noexcept {
        const float scale = Read<float>(chr + 0x6a4, 1.f);
        if (!std::isfinite(scale) || scale >= 3 || !Ready()) return;
        const UP root = Read<UP>(imageBase + 0x3c1e028), world = root ? Read<UP>(root + 0x98) : 0;
        if (world && Read<UP>(world + 8)) { radius = .42f * std::max(1.f, scale); height = 2.15f * std::max(1.f, scale); }
    }
    // A failed query is never a clear path. Both endpoints must be aligned for this native.
    bool Ray(Position a, Position b, float& t, float& up, Position* face = nullptr) const noexcept {
        if (!radius || !SN::Finite(a) || !SN::Finite(b)) return false;
        alignas(16) Position from = a, to = b, normal{}; U8 hit = 255; t = -1;
        using Cast = void*(__fastcall*)(void*, U8*, const Position*, const Position*, U32, float*, Position*);
        __try {
            if (Fn<Cast>(0xd81490)(nullptr, &hit, &from, &to, kMapOnly, &t, &normal) != &hit || hit > 1) return false;
        } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        if (!hit) { t = -1; return true; }
        up = normal.y; if (face) *face = normal; return t >= 0 && t <= 1 && SN::Finite(normal);
    }
    bool Clear(Position a, Position b) const noexcept {
        if (!radius) return false;
        if (Dist(a, b) < .001f) return true;
        float t{}, up{}; return Ray(a, b, t, up) && t < 0;
    }
    static Position At(Position p, float x, float y, float z) noexcept { return {p.x + x, p.y + y, p.z + z, 1}; }
    // Test the travel segment as well as the destination. No tunnelling on a long step.
    bool Path(Position a, Position b) const noexcept {
        if (!radius || !SN::Finite(a) || !SN::Finite(b) || Dist(a,b) > 6.f) return false;
        const float dx = b.x - a.x, dz = b.z - a.z, m = Flat(a,b);
        const float x = m > .001f ? radius * dz / m : radius, z = m > .001f ? -radius * dx / m : 0.f;
        for (float h : {.45f, height * .5f, height - .08f}) {     // from the knee up: the ground of a slope is no obstacle
            for (int i : {0,1,-1}) if (!Clear(At(a,x*i,h,z*i), At(b,x*i,h,z*i))) return false;
            if (!Clear(At(b,-radius,h,0), At(b,radius,h,0)) || !Clear(At(b,0,h,-radius), At(b,0,h,radius))) return false;
        }
        for (const auto& v : ring) if (!Clear(At(b,v[0]*radius,.55f,v[1]*radius), At(b,v[0]*radius,height,v[1]*radius))) return false;
        return true;
    }
    // One line at the waist, for getting off. Without a terrain query it does not object.
    bool Through(Position a, Position b) const noexcept { return !radius || Clear(At(a,0,height*.45f,0), At(b,0,height*.45f,0)); }
    // Anything to stand on below a point, however steep: the end of the dismount is not over a drop.
    bool Under(Position p) const noexcept { float t{}, up{}; return !radius || (Ray(At(p,0,1.3f,0), At(p,0,-2.5f,0), t, up) && t >= 0); }
    static constexpr float ring[5][2] = {{0,0},{1,0},{-1,0},{0,1},{0,-1}};
    bool Floor(Position near_, Position& out) const noexcept {
        float y{}; bool first = true;
        for (const auto& v : ring) {
            const Position a = At(near_,v[0]*radius,1.3f,v[1]*radius), b = At(a,0,-2.9f,0);   // the side of a slope counts
            float t{}, up{};
            if (!Ray(a,b,t,up) || t < 0 || up < .65f || up > 1.01f) return false;
            const float h = a.y - 2.9f*t;
            if (first) { y = h; first = false; }
            if (std::fabs(h-y) > .5f || !Clear({a.x,h+.05f,a.z,1},{a.x,y+height,a.z,1})) return false;
        }
        out = {near_.x,y+.08f,near_.z,1}; return true;
    }
};
// Wall jumps can rise high. Only consider a drop BELOW the most recent supported feet,
// and only let go early if there is still no ground for another five metres.
inline bool Supported(const Map& map, Rig& r, Position feet, Ms now) noexcept {
    if (!map.radius) return true;      // no terrain to ask: ride on as before, only the landing needs an answer
    const bool deep = r.supported && feet.y < r.ground.y - 6.f;
    if (!deep && r.sample && now-r.sample < 150) return true;
    r.sample = now;
    float t{}, up{};
    const Position a = Map::At(feet,0,.5f,0), b = Map::At(feet,0,deep ? -5.f : -.6f,0);
    if (!map.Ray(a,b,t,up)) return false;
    if (t < 0 || up < .65f) return !deep;
    const Position floor = Mix(a,b,t);
    if (std::fabs(feet.y-floor.y) <= .6f) { r.ground = floor; r.supported = true; }
    return true;
}
// Where the rider can be: the seat, or as near to it as the terrain leaves room for.
// The beast's own body, a cylinder 1.3 m round its origin, is always on the right side of the walls. The seat is not: the front one is
// 1.8 m ahead of the origin, half a metre inside a wall that the beast stands up against, and further in its leaps. So the way to it is
// walked from the beast's middle: up under what is above the beast, then out to the seat, then up again under what is above that. Every
// spot it gives is one that a body could have moved to from the beast, whatever ends the ride and whenever.
// Eased on the way back out, so that a beam or a pillar does not jolt. Never lower than the beast's own feet.
inline Position Fit(const Map& map, Rig& r, Position seat, Position feet, float dt) noexcept {
    const float far_ = Flat(seat, feet), drop = std::max(0.f, seat.y - feet.y); float down = 0, back = 0;
    if (map.radius) {
        const auto above = [&](float x, float z, float from, float y) {   // how far down a body at y has to go for its head to clear
            const Position low{x, from, z, 1}, top{x, y + map.height + .1f, z, 1}; float t{}, up{};
            return top.y > low.y && map.Ray(low, top, t, up) && t >= 0 ? (top.y - low.y) * (1 - t) : 0.f;
        };
        down = std::min(drop, above(feet.x, feet.z, feet.y + .6f, seat.y));
        if (far_ > .05f) {
            const float dx = (seat.x - feet.x) / far_, dz = (seat.z - feet.z) / far_, reach = far_ + map.radius * 2.5f, y = seat.y - down; float keep = far_;
            for (const float h : {std::max(y + .3f, feet.y + .6f), std::max(y + map.height * .45f, feet.y + .6f), std::max(y + map.height - .3f, feet.y + .6f)}) {
                float t{}, up{}; Position n{};
                if (!map.Ray({feet.x, h, feet.z, 1}, {feet.x + dx * reach, h, feet.z + dz * reach, 1}, t, up, &n) || t < 0) continue;
                const float room = up >= .65f ? 0.f : map.radius / std::max(.4f, std::fabs(n.x * dx + n.z * dz));   // a slope is ground; a wall met at an angle is nearer than the ray says
                keep = std::min(keep, std::max(0.f, t * reach - room));
            }
            back = far_ - keep;
            const float x = feet.x + dx * keep, z = feet.z + dz * keep, mid = y + map.height * .45f, more = std::min(y - feet.y, above(x, z, mid, y));
            if (more > 0) {
                float t{}, up{};   // pressed down onto a ledge: only the beast's own spot is left
                if (map.Ray({x, mid, z, 1}, {x, y - more, z, 1}, t, up) && t >= 0) back = far_; else down += more;
            }
        }
    }
    const auto ease = [&](float& v, float want, float most, float slack) { v += (want - v) * std::min(1.f, dt / (want > v ? .06f : .25f)); v = std::clamp(v, std::max(0.f, want - slack), most); if (v < .005f && want == 0) v = 0; };
    ease(r.duck, down, drop, .09f); ease(r.back, back, far_, .05f);   // within the 10 cm of margin only: a head never goes through a roof
    r.duckMax = std::max(r.duckMax, r.duck); r.backMax = std::max(r.backMax, r.back);
    const float k = far_ > .05f ? (far_ - r.back) / far_ : 1.f;
    return {feet.x + (seat.x - feet.x) * k, seat.y - r.duck, feet.z + (seat.z - feet.z) * k, 1.f};
}
// A local release may use a nearby floor only in the same world, on the same side of the wall.
// Recheck every point at release. No old ground across a jump and no indefinite hold over void.
inline void Land(const Rig& r, const SN::Reading& me) noexcept {
    if (!r.sent || !me.local || !me.hp || Foreign(me.identity,r) || !SN::Finite(r.beastWas)) return;
    const Map map(r.chr); const float yaw = SN::Yaw(r.chr);
    if (!map.radius || !std::isfinite(yaw)) return;
    // The rider's own spot can be inside a wall or above a ceiling while it sits; the beast's feet are on this side of both.
    const Position base = Map::At(r.beastWas,0,.08f,0);
    // Ground can go on behind a wall and under a vault. A way that starts at the rider only counts when the rider is on the beast's side.
    const bool here = map.Clear(Map::At(r.beastWas,0,.9f,0), Map::At(me.point,0,.9f,0));
    const auto said = [&](const char* how) { if (!Quiet()) Log("BEAST_RIDE_LAND|how=%s|here=%u|duck=%.2f|back=%.2f|rider=%.1f,%.1f,%.1f|beast=%.1f,%.1f,%.1f", how, unsigned(here), double(r.duck), double(r.back),
        double(me.point.x), double(me.point.y), double(me.point.z), double(r.beastWas.x), double(r.beastWas.y), double(r.beastWas.z)); };
    const auto put = [&](Position p) {
        Position to{};
        if (Flat(me.point,p) > 3.5f || std::fabs(me.point.y-p.y) > 5.f || !map.Floor(p,to) || !(map.Path(base,to) || (here && map.Path(me.point,to)))) return false;
        return SN::WarpTo(me.identity,to,{0,yaw,0,0},true);
    };
    const Position feet = r.beastWas;
    if (put({me.point.x,feet.y,me.point.z,1})) return said("below");
    for (float x : {1.85f,-1.85f}) {
        const float d = r.side ? x : -x;
        if (put(Map::At(feet,d*std::cos(r.yawWas),0,-d*std::sin(r.yawWas)))) return said("side");
    }
    if (put(feet) || (r.supported && std::fabs(feet.y-r.ground.y) < .8f && put(r.ground))) return said("beast");
    // Nowhere to stand, as in the middle of a leap. The beast's own spot is free air at least; the far side of a wall is not.
    if (!here) (void)SN::WarpTo(me.identity,base,{0,yaw,0,0},true);
    said(here ? "falls" : "pulled_back");
}
// Keep the inverse operation until the same character can be resolved again. No position
// is ever replayed here. A new world/handle or controller never inherits a previous release.
struct Undo { UP world{}, chr{}, ctrl{}, behavior{}; Id handle{}; bool hit{}, clip{}; };
inline Undo pending[body::kRiders]{};
inline void Retry(Undo& u, UP world) noexcept {
    if (!u.chr || !world) return;
    if (world != u.world) { u = {}; return; }
    const UP chr = SN::Resolve(world,u.handle);
    if (!chr) return;
    if (chr != u.chr || Read<Id>(chr+8) != u.handle) { u = {}; return; }
    if (u.hit) {
        const UP ctrl = Read<UP>(chr+0x60);
        if (ctrl && (ctrl != u.ctrl || body::NoPush(chr,false))) u.hit = false;
    }
    if (u.clip) {
        const UP mods = Read<UP>(chr+0x1b8), b = mods ? Read<UP>(mods+0x28) : 0;
        if (b) {
            SN::Identity t{}; t.actor=chr; t.behavior=b;
            if (b != u.behavior) u.clip=false;
            else if (Helper(t)) { if (Ours(t)) Stop(t); u.clip=false; }
        }
    }
    if (!u.hit && !u.clip) u = {};
}
inline void RetryAll(UP world) noexcept { for (auto& u : pending) if (u.chr) Retry(u,world); }
inline void Restore(const Rig& r, UP world) noexcept {
    Undo u{r.world,r.chr,r.ctrl,r.behavior,r.handle,r.off,r.behavior != 0};
    Retry(u,world); if (!u.chr) return;
    for (auto& slot : pending) if (!slot.chr || slot.chr == u.chr) { slot = u; return; }
}
} // namespace safety
