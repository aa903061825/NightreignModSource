// Included inside beast_ride::toss. All positions in this file are feet, never the sword or chest.
namespace ground {
inline constexpr V ring[] = {
    {1,0,0},{.9238795f,0,.3826834f},{.7071068f,0,.7071068f},{.3826834f,0,.9238795f},
    {0,0,1},{-.3826834f,0,.9238795f},{-.7071068f,0,.7071068f},{-.9238795f,0,.3826834f},
    {-1,0,0},{-.9238795f,0,-.3826834f},{-.7071068f,0,-.7071068f},{-.3826834f,0,-.9238795f},
    {0,0,-1},{.3826834f,0,-.9238795f},{.7071068f,0,-.7071068f},{.9238795f,0,-.3826834f}
};
enum Reason : U8 { Clear, Floor, Edge, Side, Roof, Across, Unavailable, Inside, Fall, Warp };
inline const char* Why(Reason why) noexcept {
    constexpr const char* names[] = {"clear","floor","edge","wall","ceiling","path","map_missing","inside","fall","retry"};
    return names[why];
}
struct Spot {
    V p{};
    Reason why{Clear};
    float distance{1.5f}; // minimum sampled map distance from the axis; capped at 1.5 m
    bool ok{}, changed{};
};
inline V Up(V p, float y) noexcept { p.y += y; return p; }
inline float Horizontal(const V& v) noexcept { return std::sqrt(v.x*v.x + v.z*v.z); }
inline float Radius(float size) noexcept { return .46f * std::max(1.f, size); }
inline float Height(float size) noexcept { return 1.86f * std::max(1.f, size); }
inline bool FiniteV(const V& p) noexcept { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }

// Start below the ceiling, even in a room with another walkable floor directly above it.
// A second cast from higher up also sees a stage floor which has risen through the old reference.
template<class R> inline Reason FloorAt(R& ray, V& p, V& normal, float above = .68f, float below = 4.5f) noexcept {
    if (!FiniteV(p)) return Unavailable;
    float f{};
    const int hit = ray(Up(p, above), Up(p, -below), f, normal);
    if (hit < 0) return Unavailable;
    if (!hit || normal.y < .68f || !(f > .001f && f <= 1)) return Floor;
    p.y = p.y + above - (above + below) * f;
    return Clear;
}
template<class R> inline Reason Surface(R& ray, V& p, V& normal) noexcept {
    const Reason low = FloorAt(ray, p, normal);
    if (low != Floor) return low;
    return FloorAt(ray, p, normal, 4.f, 5.f);
}
template<class R> inline bool Open(R& ray, const V& a, const V& b) noexcept {
    float f{}; V n{};
    return ray(a,b,f,n) == 0;
}
// An outbound ray may start in solid rock and see no back face. Look IN from outside
// too. An ordinary wall beside a player also stops the outward ray on its near side.
template<class R> inline bool Buried(R& ray, V p) noexcept {
    p.y += .78f;
    for (int i = 0; i < 16; i += 2) {
        const V d = ring[i], far_ = Add(p, Mul(d, 5.f));
        float f{}; V n{};
        const int out = ray(p,far_,f,n);
        if (out > 0 && n.x*d.x + n.z*d.z > .05f && std::fabs(n.y) < .62f) return true;
        if (out == 0 && ray(far_,p,f,n) > 0 && std::fabs(n.y) < .62f && f < .9999f) return true;
    }
    return false;
}
// Follow an already occupied side of the map. Three parallel tracks, from shin to
// head. The centre line always starts at the real player, even for an old peer'result Word.
template<class R> inline bool Link(R& ray, V a, V b, float size, float* limit = nullptr) noexcept {
    const V delta = Sub(b,a);
    const float m = Horizontal(delta);
    if (m < .003f) return std::fabs(delta.y) < .16f;
    if (!(m < 36.f) || std::fabs(delta.y) > .68f*m + .15f) return false;
    const V cross{delta.z*.42f*size/m,0,-delta.x*.42f*size/m};
    for (float h : {.12f, .85f, Height(size)-.03f}) {
        for (int i : {0,1,-1}) {
            const V d = Up(Mul(cross,float(i)),h);
            float f{}; V n{};
            const int hit = ray(Add(a,d),Add(b,d),f,n);
            if (hit == 0) continue;
            if (limit && hit > 0 && n.y < .5f) *limit = std::min(*limit, m*f);
            return false;
        }
    }
    for (float u=.45f; u<m-.12f; u+=.45f) {
        V p = Add(a,Mul(delta,u/m)), n{};
        if (FloorAt(ray,p,n,.36f,.52f) != Clear) return false;
    }
    return true;
}
// A circumscribed clearance ring and headroom columns. The low ring follows the
// local tangent plane on a slope. A step face cannot pass as support under one foot.
template<class R> inline Reason Room(R& ray, const V& p, const V& n, float size, float& distance, bool tight=false) noexcept {
    const float r = tight ? .4205f*std::max(1.f,size) : Radius(size);
    const float h = tight ? 1.825f*std::max(1.f,size) : Height(size);
    if (!Open(ray,Up(p,.045f),Up(p,h))) return Roof;
    // Close the gaps between spokes. This octagon encloses the whole .42 m
    // circle, including a door jamb that only grazes the space between rays.
    for (int i=0;i<16;i+=2) {
        V a = Mul(ring[i],r), b = Mul(ring[(i+2)%16],r);
        if (tight) {
            // At a previously occupied point in a narrow corridor, use an
            // octagon tangent to the capsule instead of insisting on the buffer.
            const V tangent = Mul(V{a.z,0,-a.x},.41421357f);
            b = Sub(a,tangent); a = Add(a,tangent);
        }
        for (float high : {.075f,.88f,h-.04f}) {
            const auto side = [&](V q) {
                const float tilt = high < .1f ? -(q.x*n.x+q.z*n.z)/n.y : 0.f;
                return Add(p,Up(q,high+tilt));
            };
            if (!Open(ray,side(a),side(b))) return Side;
        }
    }
    for (const V& dir : ring) {
        const float tilt = -(n.x*dir.x+n.z*dir.z) / n.y;
        for (float level : {.055f,.86f,h-.025f}) {
            const V a = Up(p,level);
            const V d = Up(dir,level < .1f ? tilt : 0.f);
            float f{}; V normal{};
            const int hit = ray(a,Add(a,Mul(d,1.5f)),f,normal);
            if (hit < 0) return Unavailable;
            if (hit) {
                if (f * 1.5f < r) return Side;
                if (normal.y < .65f) distance = std::min(distance,f*1.5f);
            }
        }
        const V rim = Add(p,Mul(dir,r));
        V sample = Up(rim,tilt*r), normal{};
        if (!Open(ray,Up(sample,.045f),Up(rim,h))) return Roof;
        const Reason under = FloorAt(ray,sample,normal,.18f,.19f);
        if (under != Clear) return under == Unavailable ? under : Edge;
        if (std::fabs(sample.y - rim.y - tilt*r) > .07f) return Edge;
    }
    return Clear;
}
template<class R> inline Spot Test(R& ray, V anchor, V want, float size, float* limit = nullptr) noexcept {
    Spot result; result.p = want;
    V n{}, ref{};
    if ((result.why = Surface(ray,anchor,ref)) != Clear || (result.why = Surface(ray,result.p,n)) != Clear) return result;
    if (!Link(ray,anchor,result.p,std::max(1.f,size),limit)) { result.why = Across; return result; }
    result.why = Room(ray,result.p,n,size,result.distance);
    if (result.why != Clear) {
        if (result.why == Unavailable || Horizontal(Sub(anchor,result.p)) > .01f) return result;
        result.why = Room(ray,result.p,n,size,result.distance,true);
        if (result.why != Clear) return result;
    }
    if (Buried(ray,result.p)) { result.why = Inside; return result; }
    result.ok = true;
    result.changed = std::fabs(result.p.y - want.y) > .004f;
    if (result.changed) result.why = Floor; else result.p.y = want.y;
    return result;
}
// Undo distance along the requested line. If even the start is tight, look for
// a little room on this side. No fall-through to an untested point.
template<class R> inline Spot Find(R& ray, const V& start, const V& want, float size, V offset = {}) noexcept {
    float limit = 40.f;
    Spot first = Test(ray,start,want,size,&limit);
    if (first.ok || first.why == Unavailable) return first;
    const auto accept = [&](Spot result) { result.changed = true; result.why = first.why; return result; };
    V under = start, n{};
    if (Surface(ray,under,n) != Clear) return first;
    const V base = Add(start,offset), way = Sub(want,base);
    const float m = Horizontal(way);
    if (m > .01f && m < 36) {
        const float top = std::min(m-.18f,limit-.08f);
        for (float d=top; d>.001f; d-=std::max(.28f,(top-d)*.66f)) {
            const Spot result = Test(ray,start,Add(base,Mul(way,d/m)),size);
            if (result.ok) return accept(result);
        }
    }
    if (const Spot result = Test(ray,start,start,size); result.ok) return accept(result);
    for (float d : {.32f,.85f}) for (int i=0; i<16; i+=2) {
        const Spot result = Test(ray,start,Add(start,Mul(ring[i],d)),size);
        if (result.ok) return accept(result);
    }
    return first;
}
} // namespace ground
