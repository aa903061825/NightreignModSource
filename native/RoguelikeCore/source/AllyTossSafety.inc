// Included by AllyToss.inc. No packet, hook or global state of its own.
// An incoming target is only a hint. Never use the carried body's position on the
// blade, or a new network copy of the thrower, to establish the side of a wall.
inline Position FeetAt(const V& p, float lift = .02f) noexcept { return {p.x,p.y+lift,p.z,1.f}; }
inline V Anchor(const Toss& x) noexcept {
    return Point_(x.own && !x.lead ? x.from : x.start);
}
inline ground::Spot LocalSpot(const Toss& x, const V& p) noexcept {
    const V a = Anchor(x);
    auto result = ground::Find(Ray,a,p,x.size);
    if (!result.ok && x.guard.backup && result.why != ground::Unavailable) {
        const V back = Point_(x.guard.reserve);
        const auto check = ground::Test(Ray,back,back,x.size);
        if (check.ok && ground::Horizontal(Sub(back,a)) < 1.f) {
            result.p = check.p; result.distance = check.distance; result.changed = result.ok = true;
        }
    }
    if (!result.ok && result.why != ground::Unavailable) {
        const V b = Point_(x.own && !x.lead ? x.start : x.from);
        // The grapple itself may have left its victim against the wall.
        const auto other = ground::Test(Ray,b,b,x.size);
        if (other.ok && ground::Horizontal(Sub(a,b)) < 8.f) {
            V floor = a, n{};
            if (ground::Surface(Ray,floor,n) != ground::Clear || ground::Buried(Ray,floor) ||
                ground::Link(Ray,floor,other.p,1.f)) {
                result.p = other.p; result.distance = other.distance; result.changed = result.ok = true;
            }
        }
    }
    return result;
}
inline void MarkChange(Toss& x, ground::Reason why) noexcept {
    if (why != ground::Clear) x.guard.reason = why;
}
inline void CorrectChest(Toss& x, V& spot, V offset) noexcept {
    const auto s_ = LocalSpot(x,Add(spot,offset));
    if (!s_.ok) { MarkChange(x,s_.why); return; }
    if (s_.changed) { spot = Sub(s_.p,offset); MarkChange(x,s_.why); }
}
inline void CheckImpact(Toss& x) noexcept {
    CorrectChest(x,x.spot,Stand(ChestDown,x.size,x.yaw + LayEnd));
}
inline void CheckBack(Toss& x) noexcept {
    const V at = Stand(LoopDown,x.size,x.yaw + LayBack);
    CorrectChest(x,x.rest,at);
    x.hop = Fling(x.chest,x.spot.y,x.rest,x.size);
    const auto skid = ground::Test(Ray,Anchor(x),Add(x.hop.fall,at),x.size);
    if (!skid.ok || skid.changed) { x.hop.fall = x.rest; MarkChange(x,skid.why); }
}
inline bool PlaceFeet(Toss& x, const SN::Reading& r, const Position& p) noexcept {
    if (!r.valid || r.identity.handle != x.allyId || !SN::Finite(p)) return false;
    const float face = Heading(x.ally);
    const bool placed = SN::WarpTo(r.identity,p,{0,Flip(std::isfinite(face) ? face : x.yaw),0,0},true);
    if (placed) { ++x.warps; x.last = p; }
    return placed;
}
// Where nobody has to be asked whether there is room: the ally lay there before the hook, or the thrower stood there.
inline Position HomeOf(const Toss& x) noexcept { return x.guard.backup ? x.guard.reserve : x.own && !x.lead ? x.from : x.start; }
inline constexpr Ms GiveUpMs = 1000, GoneMs = 6000;
// Put has just submitted the old pose's exact root (including the blend during a
// very early cut). Inspect that very point, including the last few cm of skid.
// The replacing warp in this frame wins over the pending one.
inline bool ReleaseHere(Toss& x, const SN::Reading& r, Ms now, Position& feet) noexcept {
    auto& g = x.guard;
    V p = Point_(x.last);
    if (!x.quiet) p.y -= .02f;
    const auto check = LocalSpot(x,p);
    if (check.ok) {
        if (check.changed) MarkChange(x,check.why);
        g.distance = check.distance;
        feet = check.changed ? FeetAt(check.p) : x.last;
        if ((!check.changed && g.placed) || PlaceFeet(x,r,feet)) { g.retry = 0; return true; }
        MarkChange(x,ground::Warp);
    } else MarkChange(x,check.why);
    // Streaming hole or a transient refusal by the controller. Keep the last
    // occupied point on this side, retry the terrain at a limited rate.
    if (!g.retry) { g.pending = x.last; g.wait = now; }
    g.retry = now + (now - g.wait < 3000 ? 150 : 350);
    const Position back = HomeOf(x);
    // Re-test the starting region when streamed geometry arrives. A scene transfer takes precedence in Run.
    if (SN::Finite(back)) g.placed = PlaceFeet(x,r,back);
    // Never for good: ground the ray does not see, or a nook the ally lay in all along, would hold it for the rest of the run.
    V floor = Point_(back), normal{};
    const bool gone = g.ground && ground::Surface(Ray,floor,normal) != ground::Clear;
    if (now - g.wait < (gone ? GoneMs : GiveUpMs)) return false;
    feet = SN::Finite(back) ? back : x.last; g.distance = -1; g.retry = 0;
    Log("ALLY_TOSS_GIVE_UP|why=%s|ms=%llu|ground=%u|gone=%u|placed=%u",ground::Why(g.reason),static_cast<unsigned long long>(now-g.wait),unsigned(g.ground),unsigned(gone),unsigned(g.placed));
    return true;
}
// A rival, a corrected identity in a late message, or a local reset can bypass Leave.
inline void Emergency(Toss& x, UP world, const char* why) noexcept {
    if (!x.frames || !world || SN::Resolve(world,x.allyId) != x.ally) return;
    const auto r = SN::ReadActor(world,x.ally);
    if (!r.valid || r.identity.handle != x.allyId || Dist(r.point,x.last) > 4.f) return;
    const auto p = LocalSpot(x,Anchor(x));
    const Position back = p.ok ? FeetAt(p.p) : x.own && !x.lead ? x.from : x.start;
    const bool put = PlaceFeet(x,r,back);
    Log("ALLY_TOSS_DOWN|ally=%p|clear_m=%.3f|changed=%u|why=%s|verified=%u",reinterpret_cast<void*>(x.ally),
        double(p.ok ? p.distance : -1.f),unsigned(put),why,unsigned(put && p.ok));
}
inline bool DeepContact(V p) noexcept {
    p.y += .76f;
    for (int i=0; i<16; i+=2) if (!ground::Open(Ray,p,Add(p,Mul(ground::ring[i],.19f)))) return true;
    return false;
}
// Only the owner may recover a released character. A stationary player, a boss
// or a normal brush against a wall cannot by itself count as a trap.
inline void Recover(Toss& x, const SN::Reading& r, Ms now) noexcept {
    auto& g = x.guard;
    if (!x.own || now < g.next || !SN::Finite(r.point)) return;
    const bool down = carry::Downed(x.ally);
    g.next = now + (down ? 400 : 200);
    const Position here = r.point;
    if (Dist(here,x.safe) > 13.f) { g.finished = true; return; }
    if (g.finished) return;
    const V p = Point_(here);
    const bool moving = Flat(here,g.sample) > .09f || std::fabs(here.y-g.sample.y) > .12f;
    const float travel = Flat(here,g.sample);
    g.sample = here;
    const bool falling = x.safe.y - here.y > 2.5f && Flat(here,x.safe) < 1.1f;
    if (moving && !falling) {
        // Several metres of walking away ends the check. One physics correction
        // pushing somebody deep inside a tree is not evidence of walking.
        if (Flat(here,x.safe) > 3.f && travel < 1.5f) g.finished = true;
        g.bad = 0; return;
    }
    V floor = p, n{};
    const auto status = ground::Surface(Ray,floor,n);
    if (status == ground::Unavailable) { g.bad = 0; return; }
    ground::Reason reason = ground::Clear;
    if (falling && (status != ground::Clear || floor.y > here.y + .18f || floor.y < here.y - .65f)) reason = ground::Fall;
    else if (status == ground::Clear && floor.y > here.y + .18f) reason = ground::Floor;
    else if (ground::Buried(Ray,p) || DeepContact(p)) reason = ground::Inside;
    else if (Flat(here,x.safe) < 1.f && status == ground::Clear) {
        V at = Point_(x.safe);
        if (Flat(here,x.safe) < .15f) at = Anchor(x);
        if (ground::Surface(Ray,at,n) == ground::Clear && ground::Horizontal(Sub(floor,at)) > .01f &&
            !ground::Open(Ray,ground::Up(at,.75f),ground::Up(floor,.75f))) reason = ground::Across;
    }
    if (reason == ground::Clear) { g.bad = 0; return; }
    if (++g.bad < 2 && !falling) return;
    const V origin = Anchor(x);
    auto target = LocalSpot(x,Point_(x.safe));
    if (!target.ok || ground::Horizontal(Sub(target.p,p)) < .1f) {
        const auto home = LocalSpot(x,origin);
        if (home.ok && (!target.ok || reason == ground::Inside || reason == ground::Across)) target = home;
    }
    if (!target.ok) return;
    const Position to = FeetAt(target.p);
    if (!PlaceFeet(x,r,to)) return;
    Log("ALLY_TOSS_ESCAPE|why=%s|m=%.2f|dy=%.2f|clear_m=%.3f",ground::Why(reason),double(Dist(here,to)),double(to.y-here.y),double(target.distance));
    x.safe = g.sample = to; g.bad = 0; g.next = now+350;
}
// The Tracker uses the same map filter and body test. Validate the interpolation
// too: a downward step over a lip must not lerp the root through the floor.
inline bool StepClear(const V& a, const V& b, float size) noexcept {
    if (!ground::Test(Ray,a,b,size).ok) return false;
    const V d = Sub(b,a);
    for (float u=.125f; u<1; u+=.125f) {
        const V line = Add(a,Mul(d,u));
        V p = line,n{};
        if (ground::FloorAt(Ray,p,n,.25f,.4f) != ground::Clear || p.y > line.y+.012f) return false;
    }
    return true;
}
