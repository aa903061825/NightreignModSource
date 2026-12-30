#include "../source/DmRosterAdapter.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace r = dm::roster;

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
void StableAndLeave() {
    Fixture fixture;
    for (const auto now : {r::U64{2601},r::U64{70000},r::U64{1800000}}) {
        const auto assessment=fixture.Assess(now);
        CHECK(assessment.Ready()); CHECK(assessment.memberLive[0] && assessment.memberLive[1]);
        CHECK(assessment.timestampAgeMs==now-1000);
    }
    fixture.memory.words[Slots+4*0x10]=0;
    CHECK(fixture.Assess(70000).reason==r::Reason::SourceSlotsChanged);
    NrarRosterSnapshotV1 fresh{};
    CHECK(r::Build(fresh,Base,70001,15,fixture.memory));
    CHECK(fresh.memberCount==1 && r::Assess(fresh,Base,70001,fixture.memory).Ready());
}
}
static void LinkGaps() {
    r::LinkTrace trace;
    unsigned rows=0;
    auto sink=[&](const char* fmt,auto... values) {
        char line[320]{};
        std::snprintf(line,sizeof line,fmt,values...);
        ++rows;
        if (rows==1) CHECK(std::strstr(line,"ROSTER_GAP active=1 ms=5000 native=6 authenticated=6 unresolved=0 pending=2 remote=62 actorMask=14 seen=62 fresh=62"));
        if (rows==2) CHECK(std::strstr(line,"fresh=30"));
        if (rows==3) CHECK(std::strstr(line,"active=0"));
    };
    r::LinkSample sample{6,6,0,0,62,62,62,62};
    for (unsigned t=200;t<=60000;t+=200) trace.Observe(t,sample,sink);
    CHECK(rows==0);
    sample.actor=14; sample.pending=2;
    for (unsigned t=60200;t<=80000;t+=200) trace.Observe(t,sample,sink);
    CHECK(rows==1);
    sample.fresh=30;
    trace.Observe(80200,sample,sink);
    CHECK(rows==2);
    sample.fresh=sample.actor=62; sample.pending=0;
    trace.Observe(80400,sample,sink);
    CHECK(rows==3);
    sample.authenticated=4; sample.unresolved=2;
    trace.Observe(80600,sample,sink); trace.Observe(90000,sample,sink);
    CHECK(rows==3); // a long loading gap is not five continuous seconds of evidence
}
int main() {
    LinkGaps();
    SourceAndWorldLoss(); NativeRosterMembershipFence(); ReadRaceFences(); SnapshotShape(); DirectPartyList(); StableAndLeave();
    std::printf("RESULT RosterTests pass=%u fail=%u\n",checks-failures,failures);
    return failures?1:0;
}
