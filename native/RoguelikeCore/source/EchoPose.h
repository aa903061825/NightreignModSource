// 盲击 and every other skill he can walk with only takes his upper body while his legs walk, and after a clip the copy stood in its idle pose while it was still
// carried along his way. So the copy shows the pose he really had DelayMs ago: every bone of the game's own skeleton is written down when all poses of a frame are
// done (beast_ride::body::EndFrame, before the pose DLL behind it dresses both in their skin) and put on the copy later. The clip on the copy goes on for its effects.
// Hair and cloth bones (FirstExtra on) stay the copy's own. Without the hook, or without a pose that old, the copy keeps the pose of its clip, as before.
// Included by EchoRelease.h inside namespace echo_release, which declares beast_ride::body::Hook / PoseOf in front of it.
namespace mirror {
namespace bp = beast_ride::pose; using bp::Bone;
inline constexpr int Used = bp::FirstExtra; inline constexpr U32 Count = 64; inline constexpr Time Gap = 12;      // 64 x 12 ms: longer than DelayMs at any frame rate
struct Joint { float t[3], r[4]; };
struct Past { Time at{}; Joint b[Used]{}; };
struct Body { UP chr{}, behavior{}; Time handle{}; bool have{}; Bone last[bp::Bones]{}; };      // last: what was there when everybody had written this frame
struct Track {
    Body owner{}, copy{}; Time now{}, at{}; bool live{}, show{}, put{}; U32 n{}, wrote{}, late{}, missed{};
    Past past[Count]{}; Joint then[Used]{}; Bone native[bp::Bones]{}, out[bp::Bones]{};
};
// His pose of this frame. The same bytes as we left there: the engine skipped him (a hit stop, a frame without animation), so he still stands as before.
inline void Keep(Track& x, const Bone* p) noexcept {
    const bool same = x.owner.have && !memcmp(p, x.owner.last, sizeof x.owner.last); if (x.n && x.now < x.past[(x.n - 1) % Count].at + Gap) return;
    if (same ? !x.n : !bp::Sane(p)) { ++x.missed; return; }
    const Past* old = x.n ? &x.past[(x.n - 1) % Count] : nullptr; Past& q = x.past[x.n % Count];
    if (same) memcpy(q.b, old->b, sizeof q.b); else for (int i = 0; i < Used; ++i) { memcpy(q.b[i].t, p[i].t, sizeof q.b[i].t); memcpy(q.b[i].r, p[i].r, sizeof q.b[i].r); }
    q.at = x.now; if (++x.n >= Count * 2) x.n -= Count;
}
inline bool Then(const Track& x, Time t, Joint* out) noexcept {
    const U32 have = x.n < Count ? x.n : Count; const Past* b = nullptr;
    for (U32 i = 1; i <= have; ++i) {
        const Past& a = x.past[(x.n - i) % Count];
        if (a.at > t) { b = &a; continue; }
        if (!b ? t - a.at > 250 : b->at - a.at > 600) break;      // too long ago: left over from the skill before
        if (!b) { memcpy(out, a.b, sizeof a.b); return true; }
        const float u = float(t - a.at) / float(b->at - a.at);
        for (int k = 0; k < Used; ++k) {
            const Joint &p = a.b[k], &q = b->b[k]; for (int c = 0; c < 3; ++c) out[k].t[c] = p.t[c] + (q.t[c] - p.t[c]) * u;
            const bp::Q r = bp::Mix({p.r[0], p.r[1], p.r[2], p.r[3]}, {q.r[0], q.r[1], q.r[2], q.r[3]}, u); out[k].r[0] = r.x; out[k].r[1] = r.y; out[k].r[2] = r.z; out[k].r[3] = r.w;
        }
        return true;
    }
    if (!b || b->at - t > 100) return false;      // the first frames of a skill: what came right after
    memcpy(out, b->b, sizeof b->b); return true;
}
inline void Put(Track& x, Bone* p) noexcept {
    x.put = false; if (!Then(x, x.at, x.then)) { ++x.late; x.copy.have = false; return; }
    if (!x.copy.have || memcmp(p, x.copy.last, sizeof x.copy.last)) { if (!bp::Sane(p)) { ++x.missed; x.copy.have = false; return; } memcpy(x.native, p, sizeof x.native); }
    memcpy(x.out, x.native, sizeof x.out); for (int i = 0; i < Used; ++i) { memcpy(x.out[i].t, x.then[i].t, sizeof x.then[i].t); memcpy(x.out[i].r, x.then[i].r, sizeof x.then[i].r); }
    memcpy(p, x.out, sizeof x.out); x.put = true; ++x.wrote;
}
inline void Left(Body& b, const Bone* p) noexcept { b.have = p != nullptr; if (p) memcpy(b.last, p, sizeof b.last); }

inline Track tracks[Seats]{}; inline SRWLOCK lock = SRWLOCK_INIT; inline std::atomic<bool> on{}; inline std::atomic<U32> faults{};
inline Bone* Of(const Body& b, UP world) noexcept { return b.chr && SN::Resolve(world, b.handle) == b.chr ? beast_ride::body::PoseOf(b.chr, b.behavior, bp::Bones, nullptr) : nullptr; }
inline void Shape(bool after) noexcept {      // from EndFrame, around what the others there do
    if (!on.load(std::memory_order_relaxed)) return;
    AcquireSRWLockExclusive(&lock);
    __try {
        const UP world = SN::World(); const Time clock = Now();
        for (auto& x : tracks) if (x.live) {
            if (!world || clock - x.now > 250) { x.live = x.show = x.put = x.owner.have = x.copy.have = false; continue; }      // nobody keeps it going any more
            Bone* const him = Of(x.owner, world); Bone* const it = x.show ? Of(x.copy, world) : nullptr;
            if (after) { Left(x.owner, him); if (x.put) Left(x.copy, it); continue; }
            if (him) Keep(x, him); else x.owner.have = false;
            if (it) Put(x, it); else { x.put = x.copy.have = false; if (x.show) ++x.missed; }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { for (auto& x : tracks) x.live = false; if (faults.fetch_add(1) >= 2) on = false; }
    ReleaseSRWLockExclusive(&lock);
}
inline UP BehaviorOf(UP chr) noexcept { __try { const UP m = chr ? Read<UP>(chr + 0x1b8) : 0; return m ? Read<UP>(m + 0x28) : 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
// Every frame while there is something to repeat: who, who shows it, and when.
inline void Follow(U32 seat, UP owner, Time handle, UP copy, Time copyHandle, Time now, Time at, bool show) noexcept {
    if (!on.load(std::memory_order_relaxed)) return; const UP his = BehaviorOf(owner), its = BehaviorOf(copy);
    AcquireSRWLockExclusive(&lock); Track& x = tracks[seat];
    if (x.owner.chr != owner || x.owner.handle != handle || x.owner.behavior != his) { x.owner.chr = owner; x.owner.handle = handle; x.owner.behavior = his; x.owner.have = false; x.n = 0; }
    if (x.copy.chr != copy || x.copy.handle != copyHandle || x.copy.behavior != its) { x.copy.chr = copy; x.copy.handle = copyHandle; x.copy.behavior = its; x.copy.have = false; }
    if (!x.live) x.owner.have = x.copy.have = false;
    x.now = now; x.at = at; x.show = show; x.live = true; ReleaseSRWLockExclusive(&lock);
}
struct Tally { U32 wrote{}, late{}, missed{}; };
inline Tally Take(U32 seat) noexcept { AcquireSRWLockExclusive(&lock); Track& x = tracks[seat]; const Tally r{x.wrote, x.late, x.missed}; x.wrote = x.late = x.missed = 0; x.show = false; ReleaseSRWLockExclusive(&lock); return r; }
inline void Start() noexcept { static bool tried{}; if (tried) return; tried = true; on = beast_ride::body::Hook(); Log("ECHO_POSE|on=%u", unsigned(on.load())); }
}
