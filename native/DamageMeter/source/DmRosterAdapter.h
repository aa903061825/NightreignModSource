#pragma once
#include "NrarSnapshotAbi.h"
#include <array>
#include <cstddef>
#include <cstdint>

namespace dm::roster {
using U64 = std::uint64_t;
// Worker-only. Masks index this sample's authenticated list (including the local
// slot). No persistent identifier or pointer is collected. Counters are DM traffic,
// not a claim about the game's transport.
struct LinkSample {
    unsigned native=0,authenticated=0,unresolved=0,pending=0;
    unsigned remote=0,actor=0,seen=0,fresh=0;
    bool Gap() const noexcept {
        return native!=authenticated || unresolved || remote!=actor || remote!=fresh;
    }
    bool Same(const LinkSample& b) const noexcept {
        return native==b.native && authenticated==b.authenticated && unresolved==b.unresolved &&
            pending==b.pending && remote==b.remote && actor==b.actor && seen==b.seen && fresh==b.fresh;
    }
};
struct LinkTrace {
    U64 since=0,at=0;
    LinkSample previous{};
    unsigned lines=0;
    bool reported=false;
    template<class Sink> void Observe(U64 now,const LinkSample& s,Sink log) noexcept {
        if (lines>=12) return;
        if (at && (now<at || now-at>1000)) { since=0; reported=false; }
        at=now;
        const bool gap=s.Gap();
        if (gap) {
            if (!since) since=now;
            if (now-since<5000 || (reported && s.Same(previous))) return;
        } else if (!reported) { since=0; return; }
        if (reported && gap && now-lastLine<2000) return;
        log("ROSTER_GAP active=%u ms=%llu native=%u authenticated=%u unresolved=%u pending=%u remote=%u actorMask=%u seen=%u fresh=%u",
            unsigned(gap),now-since,s.native,s.authenticated,s.unresolved,s.pending,s.remote,s.actor,s.seen,s.fresh);
        ++lines; previous=s; reported=gap; lastLine=now;
        if (!gap) since=0;
    }
private:
    U64 lastLine=0;
};
constexpr U64 WorldSlotRva = 0x03C0F0A8, PrimaryOffset = 0x174E8, OverrideOffset = 0x174F0;
constexpr U64 PlayerVtableRva = 0x02C307F8, EnemyVtableRva = 0x02C18120;
enum class Reason : unsigned {
    Ready, InvalidSchema, InvalidShape, SourceUnavailable, FutureTimestamp,
    SourceHeaderUnavailable, SourceHeaderChanged, SourceSlotsChanged,
    WorldUnavailable, WorldChanged, LocalUnavailable, LocalChanged,
    InvalidMember, DuplicateMember, LocalMemberMissing, ChangedDuringRead
};
inline const char* Name(Reason reason) noexcept {
    switch (reason) {
    case Reason::Ready: return "live_bindings_valid";
    case Reason::InvalidSchema: return "snapshot_schema_invalid";
    case Reason::InvalidShape: return "snapshot_shape_invalid";
    case Reason::SourceUnavailable: return "source_not_fresh";
    case Reason::FutureTimestamp: return "snapshot_timestamp_future";
    case Reason::SourceHeaderUnavailable: return "live_roster_header_unavailable";
    case Reason::SourceHeaderChanged: return "live_roster_header_changed";
    case Reason::SourceSlotsChanged: return "live_roster_members_changed";
    case Reason::WorldUnavailable: return "live_world_unavailable";
    case Reason::WorldChanged: return "snapshot_world_changed";
    case Reason::LocalUnavailable: return "live_controlled_actor_unavailable";
    case Reason::LocalChanged: return "snapshot_controlled_actor_changed";
    case Reason::InvalidMember: return "snapshot_member_invalid";
    case Reason::DuplicateMember: return "snapshot_member_duplicate";
    case Reason::LocalMemberMissing: return "snapshot_local_member_missing";
    case Reason::ChangedDuringRead: return "live_binding_changed_during_read";
    }
    return "unknown";
}
inline bool Pointer(U64 address) noexcept { return address >= 0x10000ULL && address < 0x0000800000000000ULL && (address & 7) == 0; }
inline bool Handle(U64 handle) noexcept { return handle && static_cast<std::uint32_t>(handle) != 0xFFFFFFFFU; }
struct Assessment {
    Reason reason = Reason::InvalidSchema;
    std::array<bool, kNrarSnapshotMaximumMembers> memberLive{};
    U64 primary = 0, overrideActor = 0, localActor = 0, localHandle = 0, timestampAgeMs = 0;
    bool Ready() const noexcept { return reason == Reason::Ready; }
};
struct SourceHeader {
    std::uint32_t generation = 0, currentIndex = 0, capacity = 0; U64 slots = 0;
};
template<class Reader>
bool ReadHeader(U64 address, SourceHeader& output, Reader& read) noexcept {
    return Pointer(address) && read(address + 0x08, output.generation) && read(address + 0x0C, output.currentIndex) &&
        read(address + 0x10, output.capacity) && read(address + 0x18, output.slots);
}
inline bool SameHeader(const SourceHeader& a, const SourceHeader& b) noexcept {
    return a.generation == b.generation && a.currentIndex == b.currentIndex && a.capacity == b.capacity && a.slots == b.slots;
}

// The party list is the player ChrSet inside the world object. NRAR 0.3.0 found
// it by scanning; every validated session it logged used route=world_direct at
// world+0x9A40 (game debug logs), so it is read directly here.
constexpr U64 PlayerSetOffset = 0x9A40;
template<class Reader>
bool Build(NrarRosterSnapshotV1& out, U64 gameBase, U64 now, U64 sequence, Reader& read) noexcept {
    out = NrarRosterSnapshotV1{}; out.structSize = sizeof(out);
    U64 world = 0, primary = 0, overrideActor = 0, localHandle = 0;
    if (!read(gameBase + WorldSlotRva, world) || !Pointer(world)) return false;
    if (!read(world + PrimaryOffset, primary) || !read(world + OverrideOffset, overrideActor)) return false;
    const U64 local = Pointer(overrideActor) ? overrideActor : primary;
    if (!Pointer(local) || !read(local + 8, localHandle) || !Handle(localHandle)) return false;
    SourceHeader header;
    if (!ReadHeader(world + PlayerSetOffset, header, read) || !header.capacity || header.capacity > kNrarSnapshotMaximumMembers || !Pointer(header.slots)) return false;
    std::uint32_t count = 0;
    for (std::uint32_t i = 0; i < header.capacity; ++i) {
        U64 actor = 0, handle = 0;
        if (!read(header.slots + i * 0x10, actor)) return false;
        if (!actor) continue;
        if (!Pointer(actor) || !read(actor + 8, handle) || !Handle(handle)) return false;
        auto& member = out.members[count];
        member.present = 1; member.sourceSlot = count; member.local = actor == local ? 1U : 0U;
        member.stableKind = 2; member.stableId = handle; member.actor = actor; member.handle = handle;
        ++count;
    }
    if (!count) return false;
    out.valid = out.sourceFresh = out.generationMatches = 1;
    out.sequence = sequence; out.observedAtMs = now;
    out.sourceHeader = world + PlayerSetOffset; out.sourceSlots = header.slots;
    out.sourceCapacity = header.capacity; out.sourceGeneration = header.generation; out.memberCount = count;
    out.world = world; out.controlledActor = local; out.controlledHandle = localHandle;
    constexpr char route[] = "world_direct";
    for (std::size_t i = 0; i < sizeof(route); ++i) out.sourceRoute[i] = route[i];
    return true;
}

// An unchanged source timestamp is not sufficient evidence of unavailability.
// Freshness is established by sourceFresh plus current native world/control/
// handle reads; an absolute age limit cannot replace those live checks.
// Reader is the production guarded process reader, injected only for fixtures.
template<class Reader>
Assessment Assess(const NrarRosterSnapshotV1& snapshot, U64 gameBase, U64 now, Reader& read) noexcept {
    Assessment result;
    if (snapshot.schemaVersion != kNrarSnapshotSchemaVersion || snapshot.structSize != sizeof(snapshot)) return result;
    result.reason = Reason::InvalidShape;
    if (!snapshot.valid || !snapshot.memberCount || snapshot.memberCount > kNrarSnapshotMaximumMembers ||
        !snapshot.sourceCapacity || snapshot.sourceCapacity > kNrarSnapshotMaximumMembers || snapshot.memberCount > snapshot.sourceCapacity ||
        !Pointer(snapshot.world) || !Pointer(snapshot.controlledActor) || !Handle(snapshot.controlledHandle) ||
        !Pointer(snapshot.sourceHeader) || !Pointer(snapshot.sourceSlots)) return result;
    result.reason = Reason::SourceUnavailable; if (!snapshot.sourceFresh) return result;
    result.reason = Reason::FutureTimestamp; if (snapshot.observedAtMs > now) return result;
    result.timestampAgeMs = now - snapshot.observedAtMs;
    U64 liveWorld = 0;
    result.reason = Reason::WorldUnavailable;
    if (!read(gameBase + WorldSlotRva, liveWorld) || !Pointer(liveWorld)) return result;
    result.reason = Reason::WorldChanged; if (liveWorld != snapshot.world) return result;
    // NRAR 0.3.0 source reader 0x36F0: header +08 generation, +0C
    // currentIndex, +10 capacity, +18 slots; entries are 0x10 bytes.
    // sourceSlot in the exported snapshot is DENSE, not this native index.
    SourceHeader header;
    result.reason = Reason::SourceHeaderUnavailable; if (!ReadHeader(snapshot.sourceHeader, header, read)) return result;
    result.reason = Reason::SourceHeaderChanged;
    if (header.generation != snapshot.sourceGeneration || header.capacity != snapshot.sourceCapacity ||
        header.slots != snapshot.sourceSlots || !Pointer(header.slots) ||
        (header.currentIndex != 0xFFFFFFFFU && header.currentIndex >= header.capacity)) return result;
    std::array<U64, kNrarSnapshotMaximumMembers> liveSlots{}; std::size_t nonempty = 0;
    result.reason = Reason::SourceSlotsChanged;
    for (std::size_t i = 0; i < header.capacity; ++i) {
        if (!read(header.slots + i * 0x10, liveSlots[i])) return result;
        if (!liveSlots[i]) continue;
        if (!Pointer(liveSlots[i])) return result;
        for (std::size_t j = 0; j < i; ++j) if (liveSlots[j] == liveSlots[i]) return result;
        ++nonempty;
    }
    if (nonempty != snapshot.memberCount) return result;
    result.reason = Reason::LocalUnavailable;
    if (!read(liveWorld + PrimaryOffset, result.primary) || !read(liveWorld + OverrideOffset, result.overrideActor)) return result;
    result.localActor = Pointer(result.overrideActor) ? result.overrideActor : result.primary;
    if (!Pointer(result.localActor) || !read(result.localActor + 8, result.localHandle) || !Handle(result.localHandle)) return result;
    result.reason = Reason::LocalChanged;
    if (result.localActor != snapshot.controlledActor || result.localHandle != snapshot.controlledHandle) return result;
    U64 localVtable = 0;
    if (!read(result.localActor, localVtable) || (localVtable != gameBase + PlayerVtableRva && localVtable != gameBase + EnemyVtableRva)) return result;
    unsigned localCount = 0;
    for (std::size_t i = 0; i < snapshot.memberCount; ++i) {
        const auto& member = snapshot.members[i];
        result.reason = Reason::InvalidMember;
        if (!member.present || !Pointer(member.actor) || !Handle(member.handle)) return result;
        bool inSlots = false; for (const auto actor : liveSlots) if (actor == member.actor) inSlots = true;
        result.reason = Reason::SourceSlotsChanged; if (!inSlots) return result;
        result.reason = Reason::DuplicateMember;
        for (std::size_t j = 0; j < i; ++j) if (snapshot.members[j].actor == member.actor || snapshot.members[j].handle == member.handle) return result;
        U64 actual = 0, vtable = 0;
        result.memberLive[i] = read(member.actor + 8, actual) && actual == member.handle && read(member.actor, vtable) &&
            (vtable == gameBase + PlayerVtableRva || vtable == gameBase + EnemyVtableRva);
        if (member.local) {
            ++localCount; result.reason = Reason::LocalChanged;
            if (!result.memberLive[i] || member.actor != result.localActor || member.handle != result.localHandle) return result;
        }
    }
    result.reason = Reason::LocalMemberMissing; if (localCount != 1) return result;
    U64 worldAgain = 0, primaryAgain = 0, overrideAgain = 0, handleAgain = 0;
    SourceHeader headerAgain;
    result.reason = Reason::ChangedDuringRead;
    if (!read(gameBase + WorldSlotRva, worldAgain) || worldAgain != liveWorld ||
        !ReadHeader(snapshot.sourceHeader, headerAgain, read) || !SameHeader(header, headerAgain) ||
        !read(liveWorld + PrimaryOffset, primaryAgain) || primaryAgain != result.primary ||
        !read(liveWorld + OverrideOffset, overrideAgain) || overrideAgain != result.overrideActor ||
        !read(result.localActor + 8, handleAgain) || handleAgain != result.localHandle) return result;
    for (std::size_t i = 0; i < header.capacity; ++i) {
        U64 actorAgain = 0;
        if (!read(header.slots + i * 0x10, actorAgain) || actorAgain != liveSlots[i]) return result;
    }
    for (std::size_t i = 0; i < snapshot.memberCount; ++i) if (result.memberLive[i]) {
        U64 actual = 0;
        if (!read(snapshot.members[i].actor + 8, actual) || actual != snapshot.members[i].handle) {
            if (snapshot.members[i].local) return result;
            result.memberLive[i] = false;
        }
    }
    result.reason = Reason::Ready; return result;
}
}
