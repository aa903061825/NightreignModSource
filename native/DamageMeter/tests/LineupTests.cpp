#include "DmLineup.h"
#include "DmLoadout.h"
#include "DmPause.h"
#include "DmNetLink.h"

namespace {
// Build.ps1 extracts the function verbatim from the Abyss source. Only its data is needed.
constexpr int kAxes = 6;
struct RelicUI {
    using SettleMate = settle_abi::MateV1;
    struct { std::vector<SettleMate> mates; bool won = false; } run_;
    struct MateRate { float score = 0, axis[6]{}; int grade = 0, rank = 0; bool mvp = false; };
    std::vector<MateRate> rate_;
    std::vector<int> order_;
    bool mvpOver_ = false;
    std::uint64_t mvpSteam_ = 0;
    void RateRun();
};
#include "AbyssRateRun.inc"

using namespace dm;
using namespace dm::lineup;
using settle_abi::RunV1;
unsigned checks = 0, failures = 0;
void Check(bool ok,const char* expression,int line) {
    ++checks; if (!ok) { ++failures; std::printf("FAIL %d %s\n",line,expression); }
}
#define CHECK(x) Check(!!(x),#x,__LINE__)
constexpr U64 A = 76561197960266001ULL, B = A+1, C = A+2, D = A+3;
constexpr std::array<U64,4> ids{A,B,C,D};
constexpr Room host{999,A,A}, client{999,A,B};
Roster Players(U64 self) {
    Roster r; r.at = 1000; r.self = self; r.nonce = self+100; r.ready = true; r.count = 4;
    for (unsigned i = 0; i < 4; ++i) r.actors[i] = {ids[i],(self == A ? 100ULL : 200ULL)+i,false};
    return r;
}
RunV1 Fixture() {
    RunV1 run{}; run.size = sizeof run; run.count = 4;
    for (unsigned i = 0; i < 4; ++i) {
        auto& p = run.mates[i];
        p.steamId = ids[i];
        p.damage = 200 + 70*i; p.taken = 30*i; p.poise = 200 - i*50; p.aggroMs = 1000 + 10*i;
        p.kills = 2*int(i); p.procs = 1+int(i); p.rescues = int(i); p.downs = 3-int(i);
    }
    run.mates[0].local = 1;
    return run;
}
void Compare(const RunV1& run) {
    RelicUI reference;
    reference.run_.mates.assign(run.mates,run.mates+run.count);
    reference.RateRun();
    const auto rate = Rate(run);
    const auto order = Pick(run,Players(A));
    CHECK(order.count == run.count);
    for (unsigned i = 0; i < run.count; ++i) {
        const auto& rr = reference.rate_[i];
        CHECK(rr.score == rate.score[i] && rate.by[rr.rank] == i);
        CHECK(order.mates[i].mvp == rr.mvp && order.mates[i].id == ids[i]);
        CHECK(order.mates[i].slot == (run.mates[i].left ? -1 : rr.rank));
    }
}
void Scores() {
    auto run = Fixture(); Compare(run);
    CHECK(Rate(run).mvp == 3);
    run.mates[3].left = 1; run.mates[3].damage = 50000; run.mates[3].downs = -1;
    Compare(run); CHECK(Pick(run,Players(A)).mates[3].slot == -1);
    run = Fixture(); run.count = 3; run.mates[0].rescues = 999; run.mates[1].rescues = -1;
    run.mates[1].downs = -1; Compare(run);
    const auto missing = Rate(run); run.mates[0].rescues = 0; run.mates[0].downs = 0;
    CHECK(Rate(run).score[0] == missing.score[0]);
    run = Fixture(); run.count = 2; run.mates[1] = run.mates[0]; run.mates[1].local = 0; run.mates[1].steamId = B;
    Compare(run); CHECK(Rate(run).mvp == -1 && Rate(run).by[0] == 0);
    run.mates[1].damage = 0; Compare(run); CHECK(Rate(run).mvp == -1);
    run.mates[1].left = 1; run.mates[1].damage = 3; Compare(run); CHECK(Rate(run).mvp == -1);
    run.count = 1; Compare(run);
    auto roster = Players(A); roster.actors[3].out = true; roster.actors[1].out = true;
    const auto down = Pick(Fixture(),roster);
    CHECK(down.mates[3].mvp && down.mates[3].slot == -1 && down.mates[1].slot == -1);
    CHECK(down.mates[2].slot == 0 && down.mates[0].slot == 1);
    // 名字相同也按汇总行的 ID 绑定，首行本机和伤害排序都不能错位。
    settle::State s; s.seq = 5; RunRecord record; record.serial = 5; record.fights.emplace_back();
    for (unsigned i = 0; i < 4; ++i) {
        Row row; row.id = ids[i]; row.delta[Damage] = 100*i;
        CopyName(row.name,sizeof row.name,"同名",sizeof "同名");
        row.local = i == 1; row.inParty = i != 2; record.fights[0].rows.push_back(row);
    }
    const auto snapshot = s.Read(&record,nullptr);
    CHECK(snapshot.mates[0].steamId == B && snapshot.mates[1].steamId == D &&
          snapshot.mates[2].steamId == C && snapshot.mates[3].steamId == A);
    const auto order = Pick(snapshot,Players(B));
    CHECK(order.mates[2].slot == -1 && order.mates[2].id == C);
    // 房主 B 把 D 排在第二行，队员 D 的 RunV1 则把自己放在首行。
    Sync origin, guest; Message msg, received;
    origin.Arm(); origin.Rise({999,B,B},Players(B),order,1000);
    CHECK(origin.TakeSend(msg));
    const auto bytes = Encode(msg);
    CHECK(Decode(bytes.data(),bytes.size(),received));
    guest.Arm(); guest.Rise({999,B,D},Players(D),order,1010);
    CHECK(guest.Receive(received,{999,B,D},1050));
    const auto lineup = guest.Read(Players(D),1060);
    for (auto& row : record.fights[0].rows) row.local = row.id == D;
    const auto onD = s.Read(&record,nullptr);
    CHECK(lineup.state == 1 && lineup.mates[1].mvp && lineup.mates[1].local && lineup.mates[1].slot == 0);
    CHECK(onD.mates[0].local && onD.mates[0].steamId == D && onD.mates[0].steamId == lineup.mates[1].steamId);
    CHECK(onD.mates[0].steamId != lineup.mates[0].steamId && !std::strcmp(onD.mates[0].name,onD.mates[1].name));
    RelicUI reference;
    reference.run_.mates.assign(onD.mates,onD.mates+onD.count);
    for (auto& mate : reference.run_.mates) if (mate.steamId == B) mate.damage = 9999;
    reference.RateRun();
    CHECK(!reference.rate_[0].mvp && reference.rate_[2].mvp && onD.mates[2].steamId == B);
    reference.mvpOver_ = true; reference.mvpSteam_ = lineup.mates[1].steamId;
    reference.RateRun();
    CHECK(reference.rate_[0].mvp && reference.rate_[0].rank == 0 && !reference.rate_[2].mvp);
}
Message Packet(int trigger = Flag) {
    const auto r = Players(A);
    return {A,r.nonce,host.id,5,trigger,Pick(Fixture(),r)};
}
void Protocol() {
    auto packet = Packet(); packet.order.mates[0].slot = -1;
    auto bytes = Encode(packet);
    Message decoded;
    CHECK(Decode(bytes.data(),bytes.size(),decoded) && Encode(decoded) == bytes);
    CHECK(decoded.order.mates[0].slot == -1 && decoded.order.mates[3].mvp && decoded.order.mates[3].slot == 0);
    CHECK(!Decode(nullptr,Bytes,decoded) && !Decode(bytes.data(),Bytes-1,decoded) && !Decode(bytes.data(),Bytes+1,decoded));
    const auto reject = [&](unsigned pos, std::uint8_t v) {
        auto bad = bytes; bad[pos] = v; CHECK(!Decode(bad.data(),bad.size(),decoded));
    };
    reject(0,0); reject(4,2); reject(6,1); reject(36,0); reject(37,5); reject(38,1);
    reject(48,1); reject(48,5); reject(49,2); reject(49,1); reject(50,bytes[40]);
    // 旧版双通道按长度分流，DMV1 还要看 magic。
    CHECK(Bytes != link::EchoBytes && Bytes != pause::Bytes && Bytes != team_wire::Bytes &&
          Bytes < loadout_wire::MinimumBytes && Bytes < wire::BytesV2 && !tree_wire::Is(bytes.data(),Bytes));
    wire::Frame regular; regular.sender=A; regular.nonce=1; regular.sequence=1;
    team_wire::Frame team; team.sender=A; team.nonce=1; team.sequence=1;
    loadout_wire::Message load;
    CHECK(!wire::Decode(bytes.data(),Bytes,regular) && !team_wire::Decode(bytes.data(),Bytes,team));
    CHECK(!loadout_wire::Decode(bytes.data(),Bytes,load) && pause::KindOf(bytes.data(),Bytes) < 0);
    const auto dms = wire::Encode(regular);
    const auto dmt = team_wire::Encode(team);
    const auto dmr = loadout_wire::Encode(A,1,Loadout{});
    CHECK(!Decode(dms.data(),dms.size(),decoded) && wire::Decode(dms.data(),dms.size(),regular));
    CHECK(!Decode(dmt.data(),dmt.size(),decoded) && team_wire::Decode(dmt.data(),dmt.size(),team));
    CHECK(!Decode(dmr.data(),dmr.size(),decoded) && loadout_wire::Decode(dmr.data(),dmr.size(),load));
}
void SyncCases() {
    const auto a = Players(A), b = Players(B);
    const auto order = Packet().order;
    auto other = order; std::swap(other.mates[0],other.mates[3]);
    Sync origin, peer; Message msg;
    origin.Rise(host,a,order,1000); CHECK(!origin.TakeSend(msg)); // 初读 7513 已高
    origin.Arm(); origin.Rise(host,a,order,1010);
    CHECK(origin.TakeSend(msg) && !origin.TakeSend(msg) && msg.trigger == Flag && msg.serial == 1);
    const auto mine = origin.Read(a,1020);
    CHECK(mine.serial == 1 && mine.state == 1 && mine.ageMs == 10 && mine.mates[0].local);
    peer.Arm(); peer.Rise(client,b,other,1020); CHECK(peer.Read(b,1030).state == 0);
    CHECK(!peer.Receive(msg,{998,A,B},1040) && !peer.Receive(msg,{999,C,B},1040));
    CHECK(peer.Receive(msg,client,1200) && !peer.Receive(msg,client,1201));
    const auto theirs = peer.Read(b,1220);
    CHECK(theirs.trigger == Flag && theirs.state == 1 && theirs.serial == 1 && theirs.ageMs == 20);
    CHECK(!theirs.mates[0].local && theirs.mates[1].local && theirs.mates[0].chrHandle == 200);
    for (unsigned i=0;i<4;++i) CHECK(theirs.mates[i].slot == mine.mates[i].slot && theirs.mates[i].steamId == mine.mates[i].steamId);
    auto noHandle = b; noHandle.actors[3].handle=0;
    CHECK(!peer.Read(noHandle,1220).mates[3].chrHandle && !peer.Read(b,2000).mates[0].chrHandle);
    // 先收房主包，后看到本机的 7513。
    ++msg.serial; peer.Arm(); CHECK(peer.Receive(msg,client,1250));
    peer.Rise(client,b,other,1300);
    CHECK(peer.Read(b,1300).serial == 2 && peer.Read(b,1300).state == 1 && peer.Read(b,1300).ageMs == 50);
    // 战绩里记的 MVP：两台机器都是房主定的那位；太久、没定、没有 MVP、认不出、单人、试拍各一
    auto seen = peer.Read(b,1300);
    U64 top = 0; for (const auto& m : seen.mates) if (m.mvp) top = m.steamId;
    CHECK(top && Decided(seen) == top && Decided(origin.Read(a,1300)) == top);
    seen.ageMs = 60001; CHECK(!Decided(seen)); seen.ageMs = 60000; CHECK(Decided(seen) == top);
    seen.trigger = Test; CHECK(!Decided(seen)); seen.trigger = Flag;
    seen.count = 1; CHECK(!Decided(seen)); seen.count = 4;
    for (auto& m : seen.mates) if (m.mvp) m.steamId = 0;
    CHECK(!Decided(seen));
    for (auto& m : seen.mates) m.mvp = 0;
    CHECK(Decided(seen) == U64(0) && !Decided({}));
    peer.Arm(); peer.Rise(client,b,other,1400); peer.Tick(1400+WaitMs-1);
    CHECK(peer.Read(b,1400+WaitMs-1).state == 0);
    peer.Tick(1400+WaitMs);
    CHECK(peer.Read(b,1750).serial == 3 && peer.Read(b,1750).state == 2 && peer.Read(b,1750).mates[0].steamId == D);
    ++msg.serial; CHECK(!peer.Receive(msg,client,1751) && peer.Read(b,1752).serial == 3);
    peer.BeginRun(); CHECK(!peer.Read(b,1800).state);
    peer.Arm(); peer.Rise({},b,other,1900); peer.Tick(2300);
    CHECK(peer.Read(b,2300).serial == 4 && peer.Read(b,2300).state == 2);
    auto solo = a; solo.count = 1; auto one = Fixture(); one.count = 1;
    Sync single; single.Arm(); single.Rise({},solo,Pick(one,solo),1010);
    const auto alone = single.Read(solo,1011);
    CHECK(alone.count == 1 && alone.state == 2 && alone.mates[0].local && alone.mates[0].slot == 0 && !alone.mates[0].mvp);
    CHECK(!single.TakeSend(msg));
}
void TestTrigger() {
    Sync server, peer;
    const auto a = Players(A), b = Players(B); auto solo = a; solo.count = 1;
    const auto order = Packet().order;
    CHECK(!peer.TriggerTest(client,b,order,1000) && !peer.TriggerTest(host,b,order,1000));
    CHECK(!server.TriggerTest({},a,order,1000) && !server.TriggerTest(host,solo,order,1000));
    auto offline = a; offline.ready = false;
    CHECK(!server.TriggerTest(host,offline,order,1000) && !server.TriggerTest(host,a,order,3000));
    CHECK(server.TriggerTest(host,a,order,1100) == 1);
    CHECK(server.Read(a,1100).trigger == Test && server.Read(a,1100).serial == 1);
    Message msg;
    CHECK(server.TakeSend(msg) && msg.trigger == Test && msg.sender == A);
    CHECK(!peer.Receive(msg,{999,C,B},1130) && peer.Receive(msg,client,1140) && !peer.Receive(msg,client,1150));
    CHECK(peer.Read(b,1160).serial == 1 && peer.Read(b,1160).trigger == Test && peer.Read(b,1160).state == 1);
    CHECK(server.TriggerTest(host,a,order,1200) == 2 && server.TakeSend(msg) && peer.Receive(msg,client,1300));
    CHECK(peer.Read(b,1310).serial == 2 && peer.Read(b,1310).ageMs == 10);
}
}
int main() {
    Scores(); Protocol(); SyncCases(); TestTrigger();
    std::printf("RESULT LineupTests pass=%u fail=%u\n",checks-failures,failures);
    return failures ? 1 : 0;
}
