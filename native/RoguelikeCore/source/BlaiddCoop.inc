// Included in relic_sys::blaidd. Only C::Poll reads channel 19824. BLD1 has no sinner picks,
// kills or popup fields. The owner's state is a full list, including actors still fading.
// Never serialize a native pointer, a local handle or a clock deadline for another PC to use.
namespace sync {
namespace I = ::sinner_invasion;
namespace C = I::coop;
namespace S = ::sinner_share;
using Id = std::uint64_t;
using Pos = N::Position;
inline constexpr U32 Magic = 0x31444c42u, Max = 6;
inline constexpr U8 Version = 2;
enum : U8 { Hello = 1, Want, State, View };
enum : U8 { Launched = 1, Dead = 2, Fading = 4, NoPoint = 8, Offered = 16 };
inline constexpr Id HelloMs = 1500, SilentMs = 6000, RequestMs = 2500, RetryMs = 350, ProxyWarpMs = 250;
inline constexpr Id AsleepMs = 600;   // room owner: an offered one still switched off here this long is given back to the caster
inline constexpr float ProxyWarpM = 10.0F;

// Each timestamp makes a round trip to its origin. echo = client's Hello, stamp = owner's State.
// epoch changes at Off, world / player replacement, or room / owner change.
#pragma pack(push, 1)
struct Head { U32 magic; U8 version, kind; std::uint16_t bytes; Id lobby, epoch, echo, stamp; U32 seq; };
struct XYZ { float x, y, z; };
struct Ask { Head h; XYZ spawn, goal; U32 level, budget; };  // offsets from caster, remaining lease in ms
struct Seen { Head h; U32 number, slot; };
struct Entry {
    Id caster; U32 number, request, age; U8 slot, level, flags, pad;
    XYZ point, home; float yaw;
};
struct Snapshot { Head h; U32 alias, group, tile; XYZ anchor; U32 count; Entry list[Max]; };
#pragma pack(pop)
static_assert(sizeof(Head) == 44 && sizeof(Ask) == 76 && sizeof(Seen) == 52 && sizeof(Entry) == 52);
static_assert(offsetof(Snapshot, list) == 72 && sizeof(Snapshot) <= sizeof(C::StateMsg));
constexpr U32 Bytes(U32 n) noexcept { return static_cast<U32>(offsetof(Snapshot, list) + n * sizeof(Entry)); }
inline Head Header(U8 kind, U32 bytes, Id lobby, Id epoch, Id echo, Id stamp, U32 seq) noexcept {
    return {Magic, Version, kind, static_cast<std::uint16_t>(bytes), lobby, epoch, echo, stamp, seq};
}
inline XYZ Wire(Pos p) noexcept { return {p.x, p.y, p.z}; }
inline Pos Point(XYZ p) noexcept { return {p.x, p.y, p.z, 1}; }
inline XYZ Relative(Pos p, Pos origin) noexcept { return {p.x-origin.x, p.y-origin.y, p.z-origin.z}; }
inline Pos From(Pos origin, XYZ d) noexcept { return {origin.x+d.x, origin.y+d.y, origin.z+d.z, 1}; }
inline bool ValidAsk(const Ask& m) noexcept {
    const Pos at = Point(m.spawn), goal = Point(m.goal);
    return m.budget && m.budget <= RequestMs && m.level >= 1 && m.level <= kDopingTop && N::Finite(at) && N::Finite(goal) &&
        Near(goal, 0, 0, 0, kTargetM + 0.01F) && Near(at, 0, 0, 0, kTargetM + kSpotFar + kLift + 1) &&
        ((Flat(at, goal) <= kSpotFar + 0.01F && std::fabs(at.y-goal.y) <= kSpotRise + kLift + 0.01F) ||
         Near(at, 0, kLift, 0, 0.01F));
}
inline bool ValidList(const Snapshot& m, U32 bytes) noexcept {
    if (m.count > Max || bytes != Bytes(m.count) || !N::Finite(Point(m.anchor))) return false;
    if (m.tile && !I::FieldTile(m.tile)) return false;
    if (m.count && (!S::AliasShape(m.alias) || m.group < 3 || m.group > 127)) return false;
    for (U32 i = 0; i < m.count; ++i) {
        const auto& e = m.list[i];
        if (!e.caster || !e.number || !e.request || e.age > kLifeMs + kDeadHoldMs + kVanishMs ||
            e.slot >= S::Slots || !e.level || e.level > kDopingTop || (e.flags & 0xe0) || e.pad ||
            !N::Finite(Point(e.point)) || !N::Finite(Point(e.home)) || !std::isfinite(e.yaw) || std::fabs(e.yaw) > 100) return false;
        for (U32 j = 0; j < i; ++j)
            if (e.slot == m.list[j].slot || e.number == m.list[j].number || e.caster == m.list[j].caster) return false;
    }
    return true;
}
inline bool Decode(const U8* data, U32 size, Id lobby, bool host, bool ownerSent, Head& h) noexcept {
    if (size < sizeof h) return false;
    memcpy(&h, data, sizeof h);
    if (h.magic != Magic || h.version != Version || h.bytes != size || h.lobby != lobby || !h.echo) return false;
    if (h.kind == Hello) return host && size == sizeof h && !h.epoch && !h.stamp && !h.seq;
    if (!h.epoch || h.stamp < h.epoch || !h.seq) return false;
    if (h.kind == State) return !host && ownerSent && size >= Bytes(0) && size <= sizeof(Snapshot);
    return host && ((h.kind == Want && size == sizeof(Ask)) || (h.kind == View && size == sizeof(Seen)));
}
inline bool Fresh(Id now, Id at, Id limit) noexcept { return at && now >= at && now - at <= limit; }
inline bool NewState(const Head& h, const Head& last, Id start, Id now) noexcept {
    return h.echo >= start && Fresh(now, h.echo, SilentMs) &&
        (h.epoch > last.epoch || (h.epoch == last.epoch && C::Newer(h.seq, last.seq) && h.stamp >= last.stamp));
}
inline bool CanAsk(Id now, Id last, Id pending) noexcept {
    return !pending && (!last || (now >= last && now-last >= kCooldownMs));
}
inline bool CanMake(U8 flags, float distance, float rise) noexcept {
    return !(flags & (Dead | Fading | NoPoint)) && distance <= C::NearDistance && std::fabs(rise) <= C::NearRise;
}
enum class Life { Active, Recall, Release };
inline Life Advance(Id now, Id born, Id died, Id fade, bool ended) noexcept {
    if (fade) return now - fade >= kVanishMs ? Life::Release : Life::Recall;
    if (ended || now-born >= kLifeMs || (died && now-died >= kDeadHoldMs)) return Life::Recall;
    return Life::Active;
}
struct Peer {
    Id id{}, hello{}, heard{}, last{}, queued{};
    U32 slot{S::NoSlot}, accepted{}, remakeNumber{}, remakes{};
    Id makeAfter{};
    Ask ask{};
};
struct Actor {
    Unit u{};
    Id caster{}, asleep{}, unreadable{}, viewAt{}, expires{}, trackAt{};
    U32 slot{S::NoSlot}, level{}, request{}, alias{}, group{};
    bool proxy{}, observed{};
    Id offerUntil{};    // room owner only: no combat or third-party copies before the caster has a proxy
    Pos shown{}; Id shownAt{};   // copy only: where it stood from our placement point, to see the owner's warp
};
struct Room {
    UP world{}, player{};
    Id lobby{}, owner{}, self{}, start{}, helloAt{}, received{}, sent{}, reliable{}, retry{}, shift{}, sampled{};
    U32 tile{}, seq{}, frameSeq{};
    bool dirty{}, host{};
    Pos localHome{}, previous{};
    Pick victim{}; Pos origin{}, spawn{};   // retained on the summoner only, never serialized
    C::Frame frame{};
    Snapshot latest{};
    Peer peers[Max]{};
    Actor actors[Max]{};
};
inline Room room{};
inline Trail trails[Max]{};   // room owner only, by room.actors slot: ground a teammate caster stood on (our own is blaidd::trail)
inline U32 requestSeq{};
inline bool Team() noexcept { return C::party.count > 1 || C::Client() || ab10::InRoom(); }
inline bool InSession(const C::PartyV1& p) noexcept {
    return room.world && p.count > 1 && room.lobby == p.lobby && room.owner == p.owner && room.self == p.self;
}
inline Peer* Member(Id id) noexcept {
    if (!id || !C::Member(id)) return nullptr;
    Peer* free = nullptr;
    for (auto& p : room.peers) {
        if (p.id == id) return &p;
        if (!free && (!p.id || !C::Member(p.id))) free = &p;
    }
    if (free) { *free = Peer{}; free->id = id; }
    return free;
}
inline bool Pending() noexcept {
    if (room.world) for (const auto& p : room.peers) if (p.id == room.self && p.queued) return true;
    return false;
}
inline Actor* Find(Id caster) noexcept {
    for (auto& a : room.actors) if (a.u.actor && a.caster == caster) return &a;
    return nullptr;
}
inline Actor* FreeActor() noexcept {
    for (auto& a : room.actors) if (!a.u.actor) return &a;
    return nullptr;
}
// A late state cannot reopen a cast after a local fallback (even if the solo actor has
// already died). A normal, previously accepted replica may still return from far sleep.
inline bool OwnEntry(const Peer& p, const Entry& e, Id now) noexcept {
    if (p.queued) {
        // Reject an old offer even inside the final request window. echo is a local
        // timestamp sent before the host minted stamp; this bound needs no clock sync.
        if ((e.flags & Offered) && !Fresh(now,p.ask.h.echo,p.ask.budget)) return false;
        return Fresh(now,p.queued,RequestMs) && p.ask.h.seq == e.request;
    }
    return p.accepted && p.accepted == e.request;
}
// this read the row from +0x70 (the character type), so every shared Blaidd was refused and deleted on the frame
// he was made, and each caster fell back to one only he could see (2.8.2 beta7 owner logs: 40 of 40).
inline bool His(UP chr, U32 alias, U32 group, U32 slot) noexcept {
    return Read<UP>(chr) == imageBase + N::EnemyVtable && N::NpcRow(chr) == kNpc &&
        Read<U32>(chr+0x78) == alias && Read<U32>(chr+0x7c) == S::High(group, slot);
}
inline bool Ours(const Actor& a) noexcept {
    const auto& u = a.u;
    return u.actor && u.world == N::World() && C::Resolves(u.world, u.actor, u.handle) && His(u.actor, a.alias, a.group, a.slot);
}
// Native deletion is deferred. Retry a refused queue operation, never touch a later occupant.
inline Actor retiring[S::Slots]{};
inline U32 retiringN{};
inline void RetryDeletes() noexcept {
    if (!retiringN) return;
    for (auto& a : retiring) if (a.u.actor) {
        if (Ours(a) && !Delete(a.u.world, a.u.actor, a.u.handle)) continue;
        Log("AB10_BLAIDD_DELETE_DONE|n=%u|slot=%u", a.u.number, a.slot);
        a = Actor{}; --retiringN;
    }
}
inline void Release(Actor& a, const char* why) noexcept {
    auto& u = a.u; if (!u.actor) return;
    const bool owned = Ours(a), ok = owned && Delete(u.world, u.actor, u.handle);
    if (owned && !ok && a.slot < S::Slots) {
        if (!retiring[a.slot].u.actor) ++retiringN;
        retiring[a.slot] = a;
    }
    Log("AB10_BLAIDD_%s|n=%u|slot=%u|caster=%llu|why=%s|owned=%u|deleted=%u", a.proxy ? "PROXY_END" : "GONE",
        u.number, a.slot, a.caster, why, unsigned(owned), unsigned(ok));
    a = Actor{}; room.dirty = true;
}
inline void Reset() noexcept {
    if (!room.world) return;
    for (auto& a : room.actors) Release(a, "reset");
    room = Room{};
}
inline bool Session(UP player, Id now) noexcept {
    const auto& p = C::party;
    const UP world = N::World();
    if (!InSession(p) || room.world != world || room.player != player) Reset();
    if (!world || !player || !S::Ready() || p.count < 2 || (!C::Host() && !C::Client()) || !C::Member(p.owner) || !C::Member(p.self)) return false;
    if (!room.world) {
        room.world = world; room.player = player; room.lobby = p.lobby; room.owner = p.owner; room.self = p.self;
        room.start = now; room.host = C::Host();
        Log("AB10_BLAIDD_ROOM|role=%s|lobby=%llu|owner=%llu|self=%llu|v=%u", room.host ? "host" : "client", p.lobby, p.owner, p.self, unsigned(Version));
    }
    const U32 map = N::Map();
    if (I::FieldTile(map)) room.tile = map;
    else if (I::FieldArea(map) && !room.tile) {
        // The sinner sampler also runs before AB10 becomes live. A late join on an overlay
        // can miss even that sample: use the owner's m60 only until we see our own tile.
        const auto& invasion = I::state;
        if (invasion.world == world && invasion.player == player && I::FieldTile(invasion.fieldTile))
            room.tile = invasion.fieldTile;
    }
    return true;
}
inline bool Send(Id peer, const void* data, U32 size, bool reliable = true) noexcept {
    const bool ok = C::net.steam.Send(peer, data, size, reliable);
    if (ok) ++C::net.sent; else ++C::net.failed;
    return ok;
}
inline bool Receive(Id from, const U8* data, U32 size, ULONGLONG now) noexcept {
    Head h{};
    if (!Decode(data,size,C::party.lobby,C::Host(),from == C::party.owner,h)) return false;
    if (!InSession(C::party) || room.world != N::World() || from == room.self || !C::Member(from)) return true;
    if (h.kind == State) {
        if (!NewState(h,room.latest.h,room.start,now)) return true;
        Snapshot m{}; memcpy(&m, data, size);
        if (!ValidList(m,size)) return false;
        if (h.epoch != room.latest.h.epoch) {
            for (auto& a : room.actors) Release(a,"owner_world");
            room.frame = {}; room.sampled = room.frameSeq = 0;
        }
        room.latest = m; room.received = now;
        return true;
    }
    auto* p = Member(from); if (!p) return true;
    if (h.kind == Hello) {
        if (h.echo > p->hello || !Fresh(now,p->heard,SilentMs)) {
            p->hello = h.echo; p->heard = now; room.dirty = true;
        }
        return true;
    }
    if (h.epoch != room.start || !Fresh(now,h.stamp,RequestMs) || !Fresh(now,p->heard,SilentMs) || h.echo > p->hello) return true;
    if (h.kind == Want) {
        Ask m{}; memcpy(&m, data, sizeof m);
        if (!ValidAsk(m)) return false;
        if (Fresh(now,h.stamp,m.budget) && CanAsk(now,p->last,p->queued) && !Find(from) && h.seq != p->accepted) {
            p->queued = now; p->ask = m;
            Log("AB10_BLAIDD_REQUEST|from=%llu|seq=%u|level=%u|route=host",from,h.seq,m.level);
        }
    } else {
        Seen m{}; memcpy(&m,data,sizeof m);
        if (m.slot >= S::Slots || !m.number) return false;
        for (auto& a : room.actors) if (a.u.actor && !a.proxy && a.u.number == m.number && a.slot == m.slot && Ours(a)) {
            if (a.offerUntil) {
                if (from != a.caster || now >= a.offerUntil || p->accepted != a.request) return true;
                if (!N::ReadActor(room.world,a.u.actor).aiKnown) return true;   // switched off here: the caster asks again (RetryMs)
                a.offerUntil = 0; a.u.born = p->last = now; room.dirty = true;
                Log("AB10_BLAIDD_COMMIT|caster=%llu|seq=%u|n=%u|slot=%u",from,a.request,a.u.number,a.slot);
            }
            const bool sent = S::Publish(m.slot);
            Log("AB10_BLAIDD_VIEW|from=%llu|n=%u|slot=%u|published=%u",from,m.number,m.slot,unsigned(sent));
        }
    }
    return true;
}

// The second character in a two-player world is unambiguous even before SteamOf becomes available.
inline UP Character(Id steam, Id now) noexcept {
    if (steam == room.self) return room.player;
    C::Refresh(room.world,now);
    const auto& r = C::roster;
    if (!r.abi || r.world != room.world) return 0;
    for (U32 i = 0; i < r.count; ++i) {
        const auto& m = r.mates[i];
        if (m.actor && (m.steam == steam || (!m.steam && r.count == 1 && C::party.count == 2)) &&
            C::Resolves(room.world,m.actor,m.handle)) return m.actor;
    }
    return 0;
}
inline bool Request(UP player, const Pos& me, const Pos& at, const Pick& t, Id now) noexcept {
    // false delegates directly to Moon's already validated solo path. A pending / live cast
    // consumes the trigger so it cannot accidentally fall through to a second creation.
    if (!Session(player,now)) { Log("AB10_BLAIDD_FALLBACK|why=no_party_or_hooks|route=solo"); return false; }
    auto* p = Member(room.self);
    if (!p) { Log("AB10_BLAIDD_FALLBACK|why=no_peer|route=solo"); return false; }
    if (!CanAsk(now,p->last,p->queued) || Find(room.self)) return true;
    const UP data = LocalData(); const int level = data ? Read<int>(data+0x68,1) : 1;
    Ask m{}; m.spawn = Relative(at,me); m.goal = Relative(t.point,me);
    m.level = level < 1 ? 1u : std::min<U32>(kDopingTop,static_cast<U32>(level));
    m.budget = static_cast<U32>(RequestMs);
    if (!ValidAsk(m)) { Log("AB10_BLAIDD_FALLBACK|why=request_shape|route=solo"); return false; }
    room.victim = t; room.spawn = at; room.origin = N::Placement(player);
    p->accepted = 0;
    if (!++requestSeq) ++requestSeq;
    m.h.seq = requestSeq; p->ask = m; p->queued = now; room.retry = 0;
    Log("AB10_BLAIDD_REQUEST|seq=%u|caster=%llu|level=%u|route=%s|leap=%.2f",requestSeq,p->id,m.level,
        room.host ? "owner_local" : "to_owner",static_cast<double>(Flat(at,t.point)));
    return true;
}
inline U32 Tile() noexcept {
    return room.tile ? room.tile : room.host ? 0u : room.latest.tile;
}
inline U32 SpawnMap() noexcept {
    const U32 map = I::MakeMap(N::Map(),Tile());
    if (!map || map == 0xffffffffu || (I::FieldArea(map) && !I::FieldTile(map))) return 0;
    return map;
}
inline bool Create(Actor& a, const Entry& e, U32 map, Pos at, Pos home, Id now) noexcept {
    if (!Ready() || !map || !N::Finite(at) || !N::Finite(home)) return false;
    const UP player = LocalPlayer();
    int count = 1;
    const bool placed = player && player == room.player && PartSafe(player,count);
    alignas(16) U8 init[N::InitBytes];
    Fill(init,map,at,e.yaw,placed ? player : 0);
    const UP chr = S::Construct(init,e.slot,e.number,&Delete);
    if (!chr) { Log("AB10_BLAIDD_SPAWN_REJECT|n=%u|slot=%u|host=%u|route=%s|part_count=%d",e.number,unsigned(e.slot),unsigned(room.host),placed ? "f6" : "bare",count); return false; }
    a = Actor{}; trails[&a-room.actors] = Trail{}; a.proxy = !room.host; a.slot = e.slot; a.level = e.level; a.caster = e.caster; a.request = e.request;
    a.alias = S::rt.alias; a.group = S::rt.group;
    auto& u = a.u; u.actor = chr; u.world = room.world; u.handle = Read<Id>(chr+8); u.number = e.number;
    u.born = now; u.map = map; u.asked = at; u.placed = placed; a.trackAt = now;
    UP held{};
    const char* why = !Ours(a) ? "identity" : !placed && !N::Detach(chr,held) ? "detach" : a.proxy && !N::Place(chr,home) ? "home" : nullptr;
    if (why) {
        const U32 type = Read<U32>(chr+0x70), row = N::NpcRow(chr), low = Read<U32>(chr+0x78), high = Read<U32>(chr+0x7c);
        if (Read<UP>(chr) == imageBase + N::EnemyVtable) (void)Delete(u.world,chr,u.handle);
        else (void)N::Delete(u.world,chr,u.handle);
        Log("AB10_BLAIDD_SPAWN_REJECT|n=%u|slot=%u|why=%s|row=%u|type=%u|id=%08x:%08x|want=%08x:%08x",e.number,a.slot,why,row,type,low,high,a.alias,S::High(a.group,a.slot));
        a = Actor{}; return false;
    }
    Log("AB10_BLAIDD_%s|n=%u|caster=%llu|req=%u|slot=%u|id=%08x:%08x|owner=%llu|route=%s|map=%08x|block=%u|level=%u|age=%u|part_count=%d|at=%.2f,%.2f,%.2f",
        a.proxy ? "PROXY" : "SPAWN",u.number,a.caster,a.request,a.slot,a.alias,S::High(a.group,a.slot),room.owner,placed ? "f6" : "bare",map,
        unsigned(N::BlockObject(chr)!=0),a.level,e.age,count,double(at.x),double(at.y),double(at.z));
    return true;
}
inline void Expire(Peer& p, const char* why, Id now) noexcept {
    const U32 seq = p.ask.h.seq;
    const Id queued = p.queued;
    p.queued = 0;
    // The owner must never make a solo actor on behalf of a teammate. Remember rejection
    // to absorb duplicated Want packets. The teammate owns its independent timeout.
    if (p.id != room.self) {
        p.accepted = seq;
        Log("AB10_BLAIDD_REQUEST_END|caster=%llu|seq=%u|why=%s",p.id,seq,why);
        return;
    }
    p.accepted = 0;
    if (!queued || solo.actor || Find(p.id) || !CanAsk(now,lastAt,0) ||
        room.player != LocalPlayer() || room.world != N::World()) return;
    const U32 map = N::Map();
    const Pos me = N::CurrentPoint(room.player), origin = N::Placement(room.player);
    if (!Ready() || !map || map == 0xffffffffu || !N::Finite(me)) return;
    Pick t = room.victim;
    // Recenter at the original ground point. Do not keep a pre-warp position.
    const XYZ delta = N::Finite(origin) && N::Finite(room.origin) ? Relative(origin,room.origin) : XYZ{};
    Pos at = From(room.spawn,delta);
    t.point = From(t.point,delta);
    if (!Near(me,at.x,at.y,at.z,kTargetM+kSpotFar+kLift+1)) at = From(me,{0,kLift,0});
    if (t.actor && C::Resolves(room.world,t.actor,t.handle)) {
        const auto hit = N::ReadActor(room.world,t.actor);
        if (hit.valid && N::Finite(hit.point)) t.point = hit.point;
    } else t.actor = 0;
    Log("AB10_BLAIDD_FALLBACK|caster=%llu|seq=%u|why=%s|wait_ms=%llu|route=solo",p.id,seq,why,now-queued);
    (void)SoloSpawn(room.player,room.world,map,me,t,at,"fallback",t.point.x,t.point.y,t.point.z,now);
    p.last = lastAt;
}
inline void Summon(Peer& p, Id now) noexcept {
    const bool remote = p.id != room.self;
    if (!C::Member(p.id) || !Fresh(now,p.queued,RequestMs) ||
        (remote && !Fresh(now,p.ask.h.stamp,p.ask.budget))) { Expire(p,"left_or_timeout",now); return; }
    if (Find(p.id)) { p.queued = 0; return; }
    const UP caster = Character(p.id,now); if (!caster) return;
    const auto r = N::ReadActor(room.world,caster);
    if (!r.valid || !r.hp || (p.id != room.self && !ab10::HoldsMoon(caster,p.id))) return;
    auto* a = FreeActor();
    if (!a || !Ready()) { Expire(p,a ? "native_guard" : "no_actor",now); return; }
    const auto& m = p.ask;
    const Pos at = From(r.point,m.spawn);
    // Use the host's copy of the actual frostbitten target when loaded. A delayed or already
    // consumed frost row still has the bounded aim vector supplied by the card holder.
    const Pick t = Target(room.world,r.point);
    if (t.actor && !room.tile && I::FieldArea(N::Map())) {
        const U32 tile = N::Block(t.actor); if (I::FieldTile(tile)) room.tile = tile;
    }
    const U32 map = SpawnMap(); if (!map) return;
    const Pos aim = From(r.point,m.goal);
    const bool match = t.actor && Near(t.point,aim.x,aim.y,aim.z,5.0F);
    const Pos goal = match ? t.point : aim;
    // This PC's own characters in the group don't matter (the parked clones of an 执行者 with 影切 kept every cast waiting).
    if ((!S::rt.attached || S::rt.world != room.world) && S::Shared(S::Inspect(room.world))) return;
    if (!C::AttachOwner(room.world)) { Expire(p,"attach",now); return; }
    // Reuse only this summoner's own vacant slot after the 60 s cooldown. One new slot per
    // cast would exhaust the 76 never-used slots (shared with 罪人) in a six-player run.
    const U32 slot = p.slot < S::Slots && S::Used(p.slot) && S::Free(S::Inspect(room.world),p.slot) ? p.slot : S::NextSlot();
    if (slot == S::NoSlot) { Expire(p,"no_slot",now); return; }
    Entry e{}; e.caster = p.id; e.request = m.h.seq; e.number = ++summons;
    e.slot = static_cast<U8>(slot); e.level = static_cast<U8>(m.level); e.yaw = std::atan2(at.x-goal.x,at.z-goal.z);
    if (!Create(*a,e,map,at,at,now)) { Expire(p,"construct",now); return; }
    p.slot = slot; p.accepted = m.h.seq; p.queued = 0;
    auto& u = a->u; u.goal = goal;
    if (remote) {
        // Do not drive the shared actor until the actual card holder has created its copy.
        // stamp predates sending Want. Retries cannot extend this lease past local fallback.
        a->offerUntil = m.h.stamp + m.budget;
    } else lastAt = p.last = now;
    if (match) { u.target = t.actor; u.targetHandle = t.handle; }
    room.dirty = true;
}
inline void Unblock(Unit& u, Id now) noexcept {
    if (!u.placed || I::MakeMap(N::Map(),Tile()) == u.map) return;
    UP was{}; const bool ok = N::Detach(u.actor,was);
    if (ok) u.placed = false;
    Log("AB10_BLAIDD_UNBLOCK|n=%u|ok=%u|after_ms=%llu",u.number,unsigned(ok),now-u.born);
}
// Apply the same replicated visual state with the received-effect path, without rebroadcasting
// it from each peer. Never heal, warp, drive actions or start combat AI on a proxy.
inline bool Effect(UP actor, U32 id) noexcept {
    if (!N::HasEffect(actor,id)) N::ApplyHere(actor,id);
    return N::HasEffect(actor,id);
}
inline void Recall(Actor& a, const char* why, Id now) noexcept {
    auto& u = a.u;
    if (u.vanishAt) return;
    u.vanishAt = now; u.why = why;
    const auto r = N::ReadActor(room.world,u.actor);
    const bool fx = Effect(u.actor,kFxOut);
    const bool frost = N::RemoveEffect(u.actor,kFrost);
    if (!a.proxy && r.valid && r.aiKnown && r.aiEnabled) (void)N::Ai(r.identity,false);
    Log("AB10_BLAIDD_VANISH|n=%u|slot=%u|proxy=%u|why=%s|fx=%u|frost_off=%u|after_ms=%llu",
        u.number,a.slot,unsigned(a.proxy),why,unsigned(fx),unsigned(frost),now-u.born);
    room.dirty = true;
}
inline bool FadingOut(Actor& a, Id now) noexcept {
    const auto& u = a.u;
    if (!u.vanishAt) return false;
    if (Advance(now,u.born,u.died,u.vanishAt,false) == Life::Release) {
        int step = N::HasEffect(u.actor,kHidden) ? 10 : -1;
        for (int i = 9; step < 0 && i >= 0; --i) if (N::HasEffect(u.actor,295130u + static_cast<U32>(i))) step = i;
        Log("AB10_BLAIDD_FADED|n=%u|slot=%u|proxy=%u|step=%d|ms=%llu",u.number,a.slot,unsigned(a.proxy),step,now-u.vanishAt);
        Release(a,u.why);
    }
    return true;
}
inline void OwnerActor(Actor& a, Id now) noexcept {
    auto& u = a.u;
    if (!Ours(a)) { Release(a,"lost"); return; }
    Unblock(u,now);
    if (a.offerUntil) {
        if (now >= a.offerUntil || !C::Member(a.caster)) { Release(a,"offer_expired"); return; }
        const auto waiting = N::ReadActor(room.world,u.actor);
        if (waiting.valid && !waiting.aiKnown && now-u.born >= AsleepMs) { Release(a,"asleep"); return; }
        if (waiting.valid && waiting.aiKnown && waiting.aiEnabled) (void)N::Ai(waiting.identity,false);
        return;
    }
    if (FadingOut(a,now)) return;
    const bool left = !C::Member(a.caster);
    if (Advance(now,u.born,u.died,0,left) == Life::Recall) {
        Recall(a,left ? "caster_left" : u.died ? "dead" : "time",now); return;
    }
    const auto r = N::ReadActor(room.world,u.actor);
    if (!r.valid) {
        if (!a.unreadable) a.unreadable = now;
        if (now-a.unreadable >= C::UnreadableMs) Recall(a,"unreadable",now);
        return;
    }
    a.unreadable = 0;
    if (!r.hp && !u.dead) {
        u.dead = true; u.died = now; room.dirty = true;
        Log("AB10_BLAIDD_DEAD|n=%u|slot=%u|after_ms=%llu",u.number,a.slot,now-u.born);
    }
    if (u.dead) return;
    const UP caster = Character(a.caster,now);
    if (caster) {
        const bool own = caster == room.player;
        Trail& walked = own ? trail : trails[&a-room.actors];
        if (!own) Remember(walked,caster,now);
        const Went went = Follow(u,walked,caster,r,now);
        if (went == Went::Lost) { Recall(a,"far",now); return; }
        if (went == Went::Warped) { room.dirty = true; (void)S::Publish(a.slot); }
    }
    if (now-u.born < kActWindowMs && !u.faced && !u.target) {
        const Pos home = N::Placement(u.actor);
        if (N::Finite(home)) { u.goal = From(home,Relative(u.goal,u.asked)); u.asked = home; }
    }
    const bool acted = u.acted, healed = u.healed;
    Drive(u,room.world,r,now,static_cast<int>(a.level));
    if (acted != u.acted || healed != u.healed) { room.dirty = true; (void)S::Publish(a.slot); }
    if (now-a.trackAt >= C::ProxyTrackMs) {
        a.trackAt = now;
        Log("AB10_BLAIDD_TRACK|n=%u|slot=%u|proxy=0|hp=%u/%u|ai=%u/%u|action=%u|frost=%u",u.number,a.slot,r.hp,r.maximumHp,
            unsigned(r.aiKnown),unsigned(r.aiEnabled),r.currentAction,unsigned(N::HasEffect(u.actor,kFrost)));
    }
}
inline void Broadcast(Id now) noexcept {
    bool live = false;
    for (const auto& a : room.actors) if (a.u.actor) live = true;
    if (!room.dirty && now-room.sent < (live ? C::StateLiveMs : C::StateEveryMs)) return;
    const Pos anchor = N::CurrentPoint(room.player); if (!N::Finite(anchor)) return;
    Snapshot m{}; m.alias = S::rt.alias; m.group = S::rt.group; m.tile = room.tile; m.anchor = Wire(anchor);
    for (const auto& a : room.actors) if (a.u.actor) {
        const auto& u = a.u;
        auto& e = m.list[m.count++]; e.caster = a.caster; e.number = u.number; e.request = a.request;
        e.age = static_cast<U32>(std::min<Id>(now-u.born,kLifeMs+kDeadHoldMs+kVanishMs));
        e.slot = static_cast<U8>(a.slot); e.level = static_cast<U8>(a.level);
        e.flags = static_cast<U8>((a.offerUntil ? Offered : 0) | (u.acted ? Launched : 0) | (u.dead ? Dead : 0) | (u.vanishAt ? Fading : 0));
        const Pos at = N::CurrentPoint(u.actor), home = N::Placement(u.actor);
        const float yaw = YawOf(u.actor);
        if (!N::Finite(at) || !N::Finite(home) || !std::isfinite(yaw)) e.flags |= NoPoint;
        else { e.point = Wire(at); e.home = Wire(home); e.yaw = yaw; }
    }
    const bool reliable = room.dirty || now-room.reliable >= C::ReliableEveryMs;
    if (reliable) room.reliable = now;
    room.dirty = false; room.sent = now;
    if (!++room.seq) ++room.seq;
    for (const auto& p : room.peers) if (p.id != room.self && C::Member(p.id) && Fresh(now,p.heard,SilentMs)) {
        Snapshot visible = m;
        visible.count = 0;
        for (U32 i = 0; i < m.count; ++i) {
            const auto& e = m.list[i];
            if (!(e.flags & Offered) || e.caster == p.id) visible.list[visible.count++] = e;
        }
        const U32 bytes = Bytes(visible.count);
        visible.h = Header(State,bytes,room.lobby,room.start,p.hello,now,room.seq);
        (void)Send(p.id,&visible,bytes,reliable);
    }
}

inline void PublishView(const Actor& a) noexcept {
    const auto& h = room.latest.h;
    Seen v{Header(View,sizeof(Seen),room.lobby,h.epoch,h.echo,h.stamp,h.seq),a.u.number,a.slot};
    const bool sent = Send(room.owner,&v,sizeof v);
    Log("AB10_BLAIDD_VIEW_SEND|n=%u|slot=%u|ok=%u",a.u.number,a.slot,unsigned(sent));
}
inline void ClientSend(Id now) noexcept {
    if (!room.helloAt || now-room.helloAt >= HelloMs) {
        const Head h = Header(Hello,sizeof(Head),room.lobby,0,now,0,0);
        if (Send(room.owner,&h,sizeof h)) room.helloAt = now;
    }
    auto* p = Member(room.self);
    if (!p || !p->queued) return;
    if (auto* copy = Find(room.self)) {
        // A successful View can have been delivered even if the reply got lost. Never
        // start a competing local actor while we hold this proxy. An explicit withdrawal
        // of an uncommitted offer, on the other hand, releases it before fallback.
        const Entry* listed = nullptr;
        for (U32 i = 0; i < room.latest.count; ++i) {
            const auto& e = room.latest.list[i];
            if (e.caster == room.self && e.request == p->ask.h.seq && e.number == copy->u.number &&
                e.slot == copy->slot) { listed = &e; break; }
        }
        if (!listed) {
            Release(*copy,"offer_withdrawn");
            Expire(*p,"offer_withdrawn",now); return;   // the owner will not run him: ours at once
        }
        else {
            if (!(listed->flags & Offered) || !Fresh(now,room.received,SilentMs)) {
                p->accepted = listed->request; p->queued = 0;
                lastAt = p->last = copy->u.born;
                Log("AB10_BLAIDD_REQUEST_OK|seq=%u|n=%u|slot=%u|confirmed=%u",listed->request,copy->u.number,
                    copy->slot,unsigned(!(listed->flags & Offered)));
            }
            return;
        }
    }
    if (!Fresh(now,p->queued,RequestMs)) { Expire(*p,room.received ? "no_ack" : "no_host",now); return; }
    if (now < room.retry || !Fresh(now,room.received,RequestMs)) return;
    auto& m = p->ask;
    if (!m.h.stamp) {
        const auto& h = room.latest.h;
        const Id elapsed = now-p->queued;
        if (elapsed+RetryMs >= RequestMs || now-room.received > C::StateEveryMs+RetryMs) return;
        m.budget = static_cast<U32>(RequestMs-elapsed-RetryMs);
        m.h = Header(Want,sizeof m,room.lobby,h.epoch,h.echo,h.stamp,m.h.seq);
    }
    if (m.h.epoch != room.latest.h.epoch) return;
    const bool sent = Send(room.owner,&m,sizeof m); room.retry = now+RetryMs;
    Log("AB10_BLAIDD_REQUEST_SEND|seq=%u|owner=%llu|ok=%u",m.h.seq,room.owner,unsigned(sent));
}
// Estimate from the same State as the actor points. A recenter here invalidates the last
// sample until a fresh packet arrives. A jump at the owner needs C::Measure's 3 confirmations.
inline bool Estimate(Id now) noexcept {
    const Pos home = N::Placement(room.player);
    if (room.sampled && N::Finite(home) && N::Finite(room.localHome) && Flat(home,room.localHome) > C::LocalShiftJump)
        room.shift = now;
    room.localHome = home;
    const auto& m = room.latest;
    if (!m.count || !Fresh(now,room.received,C::FrameStaleMs)) return false;
    if (room.frameSeq != m.h.seq) {
        const UP owner = Character(room.owner,now); if (!owner) return false;
        const Pos here = N::CurrentPoint(owner), host = Point(m.anchor);
        if (!N::Finite(here)) return false;
        const float speed = room.sampled && now > room.sampled ?
            Flat(host,room.previous)*1000.0F/static_cast<float>(now-room.sampled) : 0.0F;
        const XYZ d = Relative(here,host);
        if (C::Measure(room.frame,d.x,d.y,d.z,speed))
            Log("AB10_BLAIDD_FRAME|dx=%.2f|dy=%.2f|dz=%.2f|resets=%u",double(d.x),double(d.y),double(d.z),room.frame.resets);
        room.sampled = now; room.previous = host; room.frameSeq = m.h.seq;
    }
    return room.frame.known && !room.frame.jumps && room.received > room.shift;
}
inline const Entry* Listed(const Snapshot& m, const Actor& a) noexcept {
    if (a.alias != m.alias || a.group != m.group) return nullptr;
    for (U32 i = 0; i < m.count; ++i) {
        const auto& e = m.list[i];
        if (e.number == a.u.number && e.slot == a.slot && e.caster == a.caster) return &e;
    }
    return nullptr;
}
inline void ProxyEffects(Actor& a, const N::Reading& r) noexcept {
    auto& u = a.u;
    if (u.buffed) return;
    const bool look = Effect(u.actor,kSpiritLook), frost = Effect(u.actor,kFrost);
    const bool level = Effect(u.actor,kDoping+a.level);
    const bool fx = Effect(u.actor,kFxIn);
    u.buffed = true;
    Log("AB10_BLAIDD_PROXY_BUFF|n=%u|slot=%u|look=%u|frost=%u|level=%u|on=%u|fx_in=%u|summon=%u|hp=%u/%u",
        u.number,a.slot,unsigned(look),unsigned(frost),a.level,unsigned(level),unsigned(fx),unsigned(N::HasEffect(u.actor,kSummon)),r.hp,r.maximumHp);
}
// The owner warped him to his summoner: the native transform sync moves the copy, the entrance effect is ours to repeat.
// Measured from our placement point, which a recenter moves with him.
inline void ProxyWarp(Actor& a, const N::Reading& r, Id now) noexcept {
    const Pos base = N::Placement(room.player);
    if (!N::Finite(base) || !N::Finite(r.point)) return;
    const Pos at = Point(Relative(r.point,base));
    const bool jumped = a.u.buffed && Fresh(now,a.shownAt,ProxyWarpMs) && Flat(at,a.shown) > ProxyWarpM;
    if (jumped) {
        N::ApplyHere(a.u.actor,kFxIn);
        Log("AB10_BLAIDD_PROXY_WARP|n=%u|slot=%u|moved=%.1f",a.u.number,a.slot,double(Flat(at,a.shown)));
    }
    a.shown = at; a.shownAt = now;
}
inline void ProxyActor(Actor& a, const Pos& here, bool settled, Id now) noexcept {
    auto& u = a.u;
    if (!Ours(a)) { Release(a,"lost"); return; }
    Unblock(u,now);
    if (FadingOut(a,now)) return;
    const Entry* e = Listed(room.latest,a);
    if (!e || !Fresh(now,room.received,SilentMs) || now >= a.expires || (e->flags & Fading)) {
        Recall(a,!e ? "owner_dropped" : now >= a.expires ? "time" : (e->flags & Fading) ? "owner_fade" : "owner_silent",now); return;
    }
    const auto r = N::ReadActor(room.world,u.actor);
    if (!r.valid) {
        if (!a.unreadable) a.unreadable = now;
        if (now-a.unreadable >= C::UnreadableMs) Release(a,"unreadable");
        return;
    }
    a.unreadable = 0;
    float dist{}, rise{};
    if (I::Apart(r.point,here,dist,rise)) {
        if (dist > C::FarDistance || std::fabs(rise) > C::FarRise) { Release(a,"far"); return; }
        if (!r.aiKnown && dist > C::NearDistance) {
            if (!a.asleep) a.asleep = now;
            if (now-a.asleep >= C::AsleepDropMs) { Release(a,"asleep"); return; }
        } else a.asleep = 0;
        if (!r.aiKnown && r.hp && dist <= I::OffNearDistance && now-u.born >= I::OffNearMs && !(e->flags & Dead)) {
            if (auto* p = Member(a.caster)) {
                if (p->remakeNumber != u.number) { p->remakeNumber = u.number; p->remakes = 0; }
                if (p->remakes < I::OffRemakeCap) { ++p->remakes; Release(a,"switched_off"); return; }
            }
        }
    }
    if (settled && !(e->flags & (NoPoint | Dead))) {
        const Pos home = C::Into(room.frame,Point(e->home));
        if (C::Off(home,N::Placement(u.actor))) (void)N::Place(u.actor,home);
    }
    if (!(e->flags & (Dead | Offered))) ProxyEffects(a,r);
    ProxyWarp(a,r,now);
    if (a.viewAt && now >= a.viewAt && settled) {
        PublishView(a); a.viewAt = (e->flags & Offered) ? now+RetryMs : 0;
    }
    if (!a.observed && ((e->flags & Launched) || r.currentAction == kEntrance)) {
        a.observed = true;
        Log("AB10_BLAIDD_PROXY_ENTRANCE|n=%u|slot=%u|owner_3017=%u|local_action=%u|age=%u",u.number,a.slot,
            unsigned((e->flags & Launched)!=0),r.currentAction,e->age);
    }
    if (now-a.trackAt >= C::ProxyTrackMs) {
        a.trackAt = now;
        Log("AB10_BLAIDD_TRACK|n=%u|slot=%u|proxy=1|hp=%u/%u|ai=%u/%u|action=%u|frost=%u|frame=%u|gap=%.2f",
            u.number,a.slot,r.hp,r.maximumHp,unsigned(r.aiKnown),unsigned(r.aiEnabled),r.currentAction,
            unsigned(N::HasEffect(u.actor,kFrost)),unsigned(settled),double(Flat(r.point,C::Into(room.frame,Point(e->point)))));
    }
}
inline void Client(Id now) noexcept {
    ClientSend(now);
    const auto& m = room.latest;
    const Pos here = N::CurrentPoint(room.player);
    const bool settled = Estimate(now);
    for (auto& a : room.actors) if (a.u.actor) ProxyActor(a,here,settled,now);
    if (!settled || !N::Finite(here) || !Fresh(now,room.received,1000) || !Ready()) return;
    const U32 map = SpawnMap(); if (!map) return;
    for (U32 i = 0; i < m.count; ++i) {
        const Entry& e = m.list[i];
        auto* p = Member(e.caster);
        if ((e.flags & Offered) && e.caster != room.self) continue;
        if (e.caster == room.self && (!p || solo.actor || p->ask.h.epoch != m.h.epoch || !OwnEntry(*p,e,now))) continue;
        if (!p || now < p->makeAfter || Find(e.caster) || e.age + now-room.received >= kLifeMs) continue;
        const Pos at = C::Into(room.frame,Point(e.point)), home = C::Into(room.frame,Point(e.home));
        float dist{}, rise{};
        if (!I::Apart(at,here,dist,rise) || !CanMake(e.flags,dist,rise)) continue;
        const auto view = S::Inspect(room.world);
        if (!view.valid || view.group != m.group || !S::Free(view,e.slot) || (!S::rt.attached && S::Shared(view))) continue;
        auto* a = FreeActor();
        if (!a || !C::AttachCopy(room.world,m.alias)) continue;
        if (!Create(*a,e,map,at,home,now)) { p->makeAfter = now+C::MakeBackoffMs; continue; }
        a->expires = room.received + kLifeMs - e.age;
        PublishView(*a); a->viewAt = now+((e.flags & Offered) ? RetryMs : C::ViewAgainMs);
        ProxyActor(*a,here,true,now);
    }
}
inline void Step(UP player, Id now) noexcept {
    RetryDeletes();
    // A solo fallback stays on the ordinary Frame path, including across party refreshes.
    if (room.world && (!InSession(C::party) || !S::Ready() || (!C::Host() && !C::Client()))) {
        // Losing metadata does not revoke a Want that is already in flight. Close the
        // old actors now, but respect the original timeout before making a local one.
        if (const auto* copy = Find(room.self); copy && copy->proxy && Pending()) {
            // A View may already have committed this cast. Keep its cooldown on migration.
            lastAt = copy->u.born;
        }
        for (auto& a : room.actors) if (a.u.actor) Release(a,"session_lost");
        if (room.world == N::World() && room.player == player) {
            for (auto& p : room.peers) if (p.id == room.self && p.queued) {
                if (p.ask.h.stamp && Fresh(now,p.queued,RequestMs)) return;
                Expire(p,"session_lost",now);
            }
        }
        Reset();
    }
    if (!Team() || !Session(player,now)) return;
    if (room.host) {
        for (auto& p : room.peers) if (p.queued) Summon(p,now);
        for (auto& a : room.actors) if (a.u.actor) OwnerActor(a,now);
        Broadcast(now);
    } else Client(now);
}
#ifdef NATIVE_SELFTEST
#include "BlaiddCoopFixtures.inc"
#endif
} // namespace sync
