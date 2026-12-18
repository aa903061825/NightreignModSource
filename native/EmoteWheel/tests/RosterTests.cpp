#include "../source/EmoteRosterAdapter.h"
#include "../source/EmoteProtocol.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace r = ew::roster;
namespace p = ew::protocol;
namespace {
unsigned checks = 0, failures = 0;
void Check(bool condition, const char* label, int line) { ++checks; if (!condition) { ++failures; std::printf("FAIL line=%d %s\n", line, label); } }
#define CHECK(condition) Check((condition), #condition, __LINE__)
constexpr r::U64 Base = 0x140000000, World = 0x20000000, Local = 0x21000000, Remote = 0x22000000, Slots = 0x23000000;
constexpr r::U64 Self = 76561197960266728ULL, Peer = Self + 1;
struct Memory {
    std::map<r::U64, r::U64> words;
    r::U64 mutateAddress = 0, mutateValue = 0; unsigned mutateOnRead = 0, matches = 0;
    template<class T> bool operator()(r::U64 address, T& output) noexcept {
        if (address == mutateAddress && ++matches == mutateOnRead) words[address] = mutateValue;
        const auto found = words.find(address); if (found == words.end()) return false;
        output = static_cast<T>(found->second); return true;
    }
};
struct Fixture {
    Memory memory;
    NrarRosterSnapshotV1 snapshot{};
    Fixture() {
        snapshot.structSize = sizeof(snapshot); snapshot.valid = snapshot.sourceFresh = 1;
        snapshot.sequence = 12; snapshot.observedAtMs = 1000; snapshot.world = World;
        snapshot.controlledActor = Local; snapshot.controlledHandle = 0x100001;
        snapshot.sourceHeader = World + 0x9A40; snapshot.sourceSlots = Slots; snapshot.sourceCapacity = 6;
        snapshot.sourceGeneration = 12; snapshot.memberCount = 2;
        snapshot.members[0].present = snapshot.members[0].local = 1; snapshot.members[0].actor = Local;
        snapshot.members[0].handle = snapshot.controlledHandle; snapshot.members[0].sourceSlot = 0;
        snapshot.members[1].present = 1; snapshot.members[1].actor = Remote;
        snapshot.members[1].handle = 0x100002; snapshot.members[1].sourceSlot = 1;
        memory.words[Base + r::WorldSlotRva] = World;
        memory.words[World + r::PrimaryOffset] = Local; memory.words[World + r::OverrideOffset] = 0;
        memory.words[Local] = memory.words[Remote] = Base + r::PlayerVtableRva;
        memory.words[Local + 8] = snapshot.members[0].handle; memory.words[Remote + 8] = snapshot.members[1].handle;
        memory.words[snapshot.sourceHeader + 0x08] = 12;
        memory.words[snapshot.sourceHeader + 0x0C] = 0xFFFFFFFFU;
        memory.words[snapshot.sourceHeader + 0x10] = 6;
        memory.words[snapshot.sourceHeader + 0x18] = Slots;
        for (unsigned i = 0; i < 6; ++i) memory.words[Slots + i * 0x10] = 0;
        memory.words[Slots] = Local;
        // The exported row has sourceSlot=1, but its real native slot is 4.
        // This is the confirmed producer contract, not direct-index guessing.
        memory.words[Slots + 4 * 0x10] = Remote;
    }
    r::Assessment Assess(r::U64 now = 1000) { return r::Assess(snapshot, Base, now, memory); }
};
bool Apply(Fixture& fixture, p::Protocol& protocol, r::U64 now, r::U64 randomNonce) {
    const auto validation = fixture.Assess(now);
    if (!validation.Ready()) { protocol.SuspendRoster(); return false; }
    std::array<p::Binding, 16> members{}; std::size_t count = 0;
    for (std::size_t i = 0; i < fixture.snapshot.memberCount; ++i) if (validation.memberLive[i]) {
        auto& member = members[count++]; member.id = fixture.snapshot.members[i].local ? Self : Peer;
        member.actor = fixture.snapshot.members[i].actor; member.handle = fixture.snapshot.members[i].handle; member.local = fixture.snapshot.members[i].local != 0;
    }
    (void)protocol.SetRoster(Self, randomNonce, fixture.snapshot.world ^ fixture.snapshot.controlledActor ^ fixture.snapshot.controlledHandle, members.data(), count, now);
    return protocol.rosterReady;
}
void StableSnapshotAgeRegression() {
    Fixture fixture; p::Protocol protocol; p::Choice image; image.sticker[0] = 2;
    CHECK(Apply(fixture, protocol, 1000, 100)); const auto session = protocol.nonce;
    CHECK(protocol.Submit(image, 1000));
    for (const auto now : {r::U64{2601}, r::U64{70000}, r::U64{1800000}}) {
        CHECK(now - fixture.snapshot.observedAtMs > 1500); // The snapshot exceeds the freshness limit.
        const auto result = fixture.Assess(now);
        CHECK(result.Ready()); CHECK(result.timestampAgeMs == now - fixture.snapshot.observedAtMs);
        CHECK(result.memberLive[0] && result.memberLive[1]);
        CHECK(Apply(fixture, protocol, now, now + 100)); CHECK(protocol.nonce == session);
        CHECK(protocol.Submit(image, now));
    }
    CHECK(fixture.snapshot.sequence == 12 && fixture.snapshot.observedAtMs == 1000);
    CHECK(protocol.localEvents == 4);
    std::puts("PASS stable roster: original frozen publication stamp at 1.6s/69s/30min retains live binding and allows submission");
}
void SourceAndWorldLoss() {
    { Fixture fixture; fixture.snapshot.sourceFresh = 0; CHECK(fixture.Assess(70000).reason == r::Reason::SourceUnavailable); }
    { Fixture fixture; fixture.memory.words[Base + r::WorldSlotRva] = 0; CHECK(fixture.Assess(70000).reason == r::Reason::WorldUnavailable); }
    { Fixture fixture; fixture.memory.words[Base + r::WorldSlotRva] = World + 0x100000; CHECK(fixture.Assess(70000).reason == r::Reason::WorldChanged); }
    { Fixture fixture; fixture.memory.words[World + r::PrimaryOffset] = 0; CHECK(fixture.Assess(70000).reason == r::Reason::LocalUnavailable); }
    { Fixture fixture; fixture.memory.words[World + r::PrimaryOffset] = Remote; CHECK(fixture.Assess(70000).reason == r::Reason::LocalChanged); }
    { Fixture fixture; fixture.memory.words[World + r::OverrideOffset] = Remote; CHECK(fixture.Assess(70000).reason == r::Reason::LocalChanged); }
    { Fixture fixture; fixture.memory.words[Local + 8] = 0x100099; CHECK(fixture.Assess(70000).reason == r::Reason::LocalChanged); }
    { Fixture fixture; fixture.memory.words[Local] = 0; CHECK(fixture.Assess(70000).reason == r::Reason::LocalChanged); }
    { Fixture fixture; fixture.memory.words.erase(World + r::PrimaryOffset); CHECK(fixture.Assess(70000).reason == r::Reason::LocalUnavailable); }
    std::puts("PASS stable timestamp does not authorize missing/stale source, unloaded world, changed control or reused local actor");
}
void NativeRosterMembershipFence() {
    { Fixture fixture; CHECK(fixture.snapshot.members[1].sourceSlot == 1); CHECK(fixture.memory.words[Slots + 0x10] == 0); CHECK(fixture.Assess().Ready()); }
    { Fixture fixture; fixture.memory.words[Slots + 4 * 0x10] = 0; CHECK(fixture.Assess().reason == r::Reason::SourceSlotsChanged); CHECK(fixture.memory.words[Remote + 8] == fixture.snapshot.members[1].handle); }
    { Fixture fixture; fixture.memory.words[Slots + 2 * 0x10] = 0x24000000; CHECK(fixture.Assess().reason == r::Reason::SourceSlotsChanged); }
    { Fixture fixture; fixture.memory.words[Slots + 4 * 0x10] = Local; CHECK(fixture.Assess().reason == r::Reason::SourceSlotsChanged); }
    { Fixture fixture; fixture.memory.words[fixture.snapshot.sourceHeader + 0x08] = 13; CHECK(fixture.Assess().reason == r::Reason::SourceHeaderChanged); }
    { Fixture fixture; fixture.memory.words[fixture.snapshot.sourceHeader + 0x10] = 5; CHECK(fixture.Assess().reason == r::Reason::SourceHeaderChanged); }
    { Fixture fixture; fixture.memory.words[fixture.snapshot.sourceHeader + 0x18] = Slots + 0x1000; CHECK(fixture.Assess().reason == r::Reason::SourceHeaderChanged); }
    { Fixture fixture; fixture.memory.words[fixture.snapshot.sourceHeader + 0x0C] = 6; CHECK(fixture.Assess().reason == r::Reason::SourceHeaderChanged); }
    { Fixture fixture; fixture.memory.words.erase(fixture.snapshot.sourceHeader + 0x08); CHECK(fixture.Assess().reason == r::Reason::SourceHeaderUnavailable); }
    { Fixture fixture; fixture.memory.words[Remote + 8] = 0x100099; const auto result = fixture.Assess(); CHECK(result.Ready()); CHECK(result.memberLive[0] && !result.memberLive[1]); }
    std::puts("PASS live header/slots: dense row indices, leave with old actor still readable, join, generation/header changes and remote handle reuse");
}
void LeaveThenCurrentSnapshot() {
    Fixture fixture; p::Protocol protocol; p::Choice image; image.sticker[0] = 1;
    CHECK(Apply(fixture, protocol, 1000, 100)); const auto oldNonce = protocol.nonce;
    CHECK(protocol.Find(Peer) != nullptr);
    fixture.memory.words[Slots + 4 * 0x10] = 0;
    CHECK(!Apply(fixture, protocol, 70000, 200)); CHECK(!protocol.rosterReady); CHECK(!protocol.Submit(image, 70000));
    // The producer publishes the new current membership. Its old actor object
    // can remain allocated, but membership is determined by the live slots.
    fixture.snapshot.memberCount = 1; fixture.snapshot.observedAtMs = 70000; ++fixture.snapshot.sequence;
    CHECK(Apply(fixture, protocol, 70001, 201)); CHECK(protocol.nonce != oldNonce); CHECK(protocol.Find(Peer) == nullptr);
    CHECK(protocol.Submit(image, 70001));
    std::puts("PASS leave: stale copied membership suspends traffic, new authoritative membership removes peer and replaces session");
}
void ReadRaceFences() {
    { Fixture fixture; fixture.memory.mutateAddress = Base + r::WorldSlotRva; fixture.memory.mutateOnRead = 2; fixture.memory.mutateValue = 0; CHECK(fixture.Assess().reason == r::Reason::ChangedDuringRead); }
    { Fixture fixture; fixture.memory.mutateAddress = World + r::PrimaryOffset; fixture.memory.mutateOnRead = 2; fixture.memory.mutateValue = Remote; CHECK(fixture.Assess().reason == r::Reason::ChangedDuringRead); }
    { Fixture fixture; fixture.memory.mutateAddress = fixture.snapshot.sourceHeader + 0x08; fixture.memory.mutateOnRead = 2; fixture.memory.mutateValue = 13; CHECK(fixture.Assess().reason == r::Reason::ChangedDuringRead); }
    { Fixture fixture; fixture.memory.mutateAddress = Slots + 4 * 0x10; fixture.memory.mutateOnRead = 2; fixture.memory.mutateValue = 0; CHECK(fixture.Assess().reason == r::Reason::ChangedDuringRead); }
    { Fixture fixture; fixture.memory.mutateAddress = Local + 8; fixture.memory.mutateOnRead = 3; fixture.memory.mutateValue = 0x100099; CHECK(fixture.Assess().reason == r::Reason::ChangedDuringRead); }
    { Fixture fixture; fixture.memory.mutateAddress = Remote + 8; fixture.memory.mutateOnRead = 2; fixture.memory.mutateValue = 0x100099; const auto result = fixture.Assess(); CHECK(result.Ready() && !result.memberLive[1]); }
    std::puts("PASS second reads reject world/control/header/slot/local-handle races; unstable remote is excluded");
}
void SnapshotShape() {
    { Fixture fixture; fixture.snapshot.schemaVersion = 99; CHECK(fixture.Assess().reason == r::Reason::InvalidSchema); }
    { Fixture fixture; --fixture.snapshot.structSize; CHECK(fixture.Assess().reason == r::Reason::InvalidSchema); }
    { Fixture fixture; fixture.snapshot.valid = 0; CHECK(fixture.Assess().reason == r::Reason::InvalidShape); }
    { Fixture fixture; fixture.snapshot.memberCount = 0; CHECK(fixture.Assess().reason == r::Reason::InvalidShape); }
    { Fixture fixture; fixture.snapshot.memberCount = 17; CHECK(fixture.Assess().reason == r::Reason::InvalidShape); }
    { Fixture fixture; fixture.snapshot.sourceCapacity = 1; CHECK(fixture.Assess().reason == r::Reason::InvalidShape); }
    { Fixture fixture; fixture.snapshot.observedAtMs = 1001; CHECK(fixture.Assess().reason == r::Reason::FutureTimestamp); }
    { Fixture fixture; fixture.snapshot.members[0].present = 0; CHECK(fixture.Assess().reason == r::Reason::InvalidMember); }
    { Fixture fixture; fixture.snapshot.members[1].handle = fixture.snapshot.members[0].handle; CHECK(fixture.Assess().reason == r::Reason::DuplicateMember); }
    { Fixture fixture; fixture.snapshot.members[0].local = 0; CHECK(fixture.Assess().reason == r::Reason::LocalMemberMissing); }
    { Fixture fixture; fixture.snapshot.members[1].local = 1; CHECK(fixture.Assess().reason == r::Reason::LocalChanged); }
    std::puts("PASS malformed snapshot, duplicate identities and missing local binding remain fail closed");
}
void DirectPartyList() {
    {
        Fixture fixture; NrarRosterSnapshotV1 built{};
        CHECK(fixture.snapshot.sourceHeader == World + r::PlayerSetOffset);
        CHECK(r::Build(built, Base, 5000, 7, fixture.memory));
        CHECK(built.schemaVersion == kNrarSnapshotSchemaVersion && built.structSize == sizeof(built));
        CHECK(built.valid && built.sourceFresh && built.sequence == 7 && built.observedAtMs == 5000);
        CHECK(built.world == World && built.controlledActor == Local && built.controlledHandle == 0x100001);
        CHECK(built.sourceHeader == World + r::PlayerSetOffset && built.sourceSlots == Slots && built.sourceCapacity == 6 && built.sourceGeneration == 12);
        CHECK(built.memberCount == 2);
        CHECK(built.members[0].actor == Local && built.members[0].local == 1 && built.members[0].sourceSlot == 0 && built.members[0].handle == 0x100001);
        CHECK(built.members[1].actor == Remote && built.members[1].local == 0 && built.members[1].sourceSlot == 1 && built.members[1].handle == 0x100002);
        const auto result = r::Assess(built, Base, 5000, fixture.memory);
        CHECK(result.Ready()); CHECK(result.memberLive[0] && result.memberLive[1]);
        fixture.snapshot = built; p::Protocol protocol; CHECK(Apply(fixture, protocol, 5000, 100)); CHECK(protocol.Find(Peer) != nullptr);
    }
    { // Leave: the slot clears, the next read publishes only the local player.
        Fixture fixture; fixture.memory.words[Slots + 4 * 0x10] = 0; NrarRosterSnapshotV1 built{};
        CHECK(r::Build(built, Base, 5000, 8, fixture.memory)); CHECK(built.memberCount == 1 && built.members[0].local == 1);
        CHECK(r::Assess(built, Base, 5000, fixture.memory).Ready());
    }
    { // Override actor (spectating/possession) is the controlled body.
        Fixture fixture; fixture.memory.words[World + r::OverrideOffset] = Remote; NrarRosterSnapshotV1 built{};
        CHECK(r::Build(built, Base, 5000, 9, fixture.memory)); CHECK(built.controlledActor == Remote);
        CHECK(built.members[0].local == 0 && built.members[1].local == 1);
    }
    { Fixture fixture; fixture.memory.words[Base + r::WorldSlotRva] = 0; NrarRosterSnapshotV1 built{}; CHECK(!r::Build(built, Base, 5000, 1, fixture.memory)); CHECK(!built.valid); }
    { Fixture fixture; fixture.memory.words[World + r::PrimaryOffset] = 0; NrarRosterSnapshotV1 built{}; CHECK(!r::Build(built, Base, 5000, 1, fixture.memory)); }
    { Fixture fixture; fixture.memory.words[World + r::PlayerSetOffset + 0x10] = 0; NrarRosterSnapshotV1 built{}; CHECK(!r::Build(built, Base, 5000, 1, fixture.memory)); }
    { Fixture fixture; fixture.memory.words[World + r::PlayerSetOffset + 0x10] = 17; NrarRosterSnapshotV1 built{}; CHECK(!r::Build(built, Base, 5000, 1, fixture.memory)); }
    { Fixture fixture; fixture.memory.words[World + r::PlayerSetOffset + 0x18] = 0; NrarRosterSnapshotV1 built{}; CHECK(!r::Build(built, Base, 5000, 1, fixture.memory)); }
    { Fixture fixture; fixture.memory.words.erase(Slots + 2 * 0x10); NrarRosterSnapshotV1 built{}; CHECK(!r::Build(built, Base, 5000, 1, fixture.memory)); }
    { Fixture fixture; fixture.memory.words[Remote + 8] = 0xFFFFFFFFU; NrarRosterSnapshotV1 built{}; CHECK(!r::Build(built, Base, 5000, 1, fixture.memory)); }
    { Fixture fixture; fixture.memory.words[Slots + 2 * 0x10] = 0x24000003; NrarRosterSnapshotV1 built{}; CHECK(!r::Build(built, Base, 5000, 1, fixture.memory)); }
    { Fixture fixture; for (unsigned i = 0; i < 6; ++i) fixture.memory.words[Slots + i * 0x10] = 0; NrarRosterSnapshotV1 built{}; CHECK(!r::Build(built, Base, 5000, 1, fixture.memory)); }
    { // Local player not in the party list: built, but Assess fails closed.
        Fixture fixture; fixture.memory.words[Slots] = 0; NrarRosterSnapshotV1 built{};
        CHECK(r::Build(built, Base, 5000, 1, fixture.memory)); CHECK(r::Assess(built, Base, 5000, fixture.memory).reason == r::Reason::LocalMemberMissing);
    }
    std::puts("PASS direct party list: world+0x9A40 player set, dense rows, leave, override body, unreadable/invalid list fails closed");
}
}
int main() {
    StableSnapshotAgeRegression(); SourceAndWorldLoss(); NativeRosterMembershipFence(); LeaveThenCurrentSnapshot(); ReadRaceFences(); SnapshotShape(); DirectPartyList();
    std::printf("Roster adapter checks: %u, failures: %u\n", checks, failures);
    std::puts("Production adapter with injected native-memory reads; real co-op rendering/gesture replication remains manual testing.");
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
