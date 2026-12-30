#include "DmKudos.h"
#include "DmLineup.h"
#include "DmLoadout.h"
#include "DmNetLink.h"
#include "DmPause.h"
#include "DmRecords.h"

namespace {
using namespace dm;
constexpr U64 A = 76561197960266001ULL, B = A+1, C = A+2, Stranger = A+99;
constexpr U64 Trip = 109775243000000007ULL, Token = 0xFEDCBA9876543210ULL;
unsigned checks = 0, failures = 0;
void Check(bool ok, const char* text, int line) {
    ++checks;
    if (!ok) { std::printf("FAIL %d %s\n",line,text); ++failures; }
}
#define CHECK(x) Check(!!(x),#x,__LINE__)

kudos::Room Party(U64 self, U64 trip = Trip, unsigned count = 3) {
    std::vector<Sample> players;
    for (unsigned i = 0; i < count; ++i) {
        auto& s = players.emplace_back();
        s.id = A+i; s.inParty = true; s.local = s.id == self;
    }
    auto& gone = players.emplace_back(); gone.id = Stranger; gone.inParty = false;
    settle::State state; state.seq = 7; state.Observe(players,true);
    return kudos::FromRoster(state,trip,self,Token);
}

void Protocol() {
    const auto bytes = kudos::Encode({A,Token,Trip,B});
    const auto* p = bytes.data();
    CHECK(bytes.size() == 40 && !std::memcmp(p,"DMK1\x01\x00\x28\x00",8));
    CHECK(wire::Get(p+8,8) == A && wire::Get(p+16,8) == Token && wire::Get(p+24,8) == Trip && wire::Get(p+32,8) == B);
    kudos::Message parsed;
    CHECK(kudos::Decode(p,bytes.size(),parsed) && parsed.from == A && parsed.to == B &&
          parsed.nonce == Token && parsed.expedition == Trip);
    CHECK(!kudos::Decode(nullptr,bytes.size(),parsed));
    for (std::size_t n = 0; n <= bytes.size()+1; ++n)
        if (n != bytes.size()) CHECK(!kudos::Decode(p,n,parsed));
    for (int i : {0,4,6}) {
        auto bad = bytes; bad[i] ^= 3;
        CHECK(!kudos::Decode(bad.data(),bad.size(),parsed));
    }
    for (int i : {8,16,24,32}) {
        auto bad = bytes; wire::Put(bad.data()+i,0,8);
        CHECK(!kudos::Decode(bad.data(),bad.size(),parsed));
    }
    const auto self = kudos::Encode({A,Token,Trip,A});
    CHECK(!kudos::Decode(self.data(),self.size(),parsed));

    // All parsers reject the short frame. Existing DMS1 still round-trips.
    wire::Frame frame; team_wire::Frame team; lineup::Message lineupMsg;
    loadout_wire::Message loadout; tree_wire::Message tree; link::EchoPacket echo; pause::Packet pauseMsg;
    CHECK(!wire::Decode(p,bytes.size(),frame) && !team_wire::Decode(p,bytes.size(),team));
    CHECK(!loadout_wire::Decode(p,bytes.size(),loadout) && !tree_wire::Decode(p,bytes.size(),tree));
    CHECK(!lineup::Decode(p,bytes.size(),lineupMsg) && !link::DecodeEcho(p,bytes.size(),echo));
    CHECK(!pause::Decode(p,bytes.size(),pauseMsg) && !pause::Decode(p,bytes.size(),pauseMsg,pause::Shrink));
    frame.sender = A; frame.nonce = Token; frame.sequence = 5;
    const auto old = wire::Encode(frame);
    CHECK(!kudos::Decode(old.data(),old.size(),parsed) && wire::Decode(old.data(),old.size(),frame) && frame.sequence == 5);
}

void RoomAndLifetime() {
    kudos::Sync a,b,c;
    const kudos::Message ab{A,Token,Trip,B};
    CHECK(!a.Read().seq && !a.Give(B) && !c.Receive(A,Token,ab));
    c.Publish(0,Party(C),nullptr);
    CHECK(!c.Receive(A,Token,ab));
    c.Publish(22,Party(C,0),nullptr);
    CHECK(!c.Give(A) && !c.Receive(A,Token,ab));
    a.Publish(7,Party(A),nullptr); b.Publish(1,Party(B),nullptr); c.Publish(22,Party(C),nullptr);
    CHECK(!a.Give(0) && !a.Give(A) && !a.Give(Stranger));
    CHECK(!c.Receive(B,Token,ab) && !c.Receive(C,Token,{C,Token,Trip,B}));
    CHECK(!c.Receive(Stranger,Token,{Stranger,Token,Trip,A}) && !c.Receive(A,Token,{A,Token,Trip,Stranger}));
    CHECK(!c.Receive(A,Token+1,ab) && !c.Receive(A,Token,{A,Token,Trip,A}) && !c.Read().count);
    CHECK(a.Give(B) && !a.Give(B) && a.Read().count == 1);
    CHECK(a.Read().pairs[0].from == A && a.Read().pairs[0].to == B);
    kudos::Batch pending;
    a.Drain(pending,false);
    CHECK(pending.count == 1 && pending.seq == 7 && pending.pairs[0].to == B);
    std::vector<U64> recipients;
    const auto deliver = [&](U64 peer,const kudos::Buffer& bytes) {
        recipients.push_back(peer);
        kudos::Message msg;
        CHECK(kudos::Decode(bytes.data(),bytes.size(),msg));
        auto& receiver = peer == B ? b : c;
        CHECK(receiver.Receive(A,Token,msg));
        CHECK(!receiver.Receive(A,Token,msg)); // Messages + Legacy and another nonce
        msg.nonce++;
        CHECK(!receiver.Receive(A,msg.nonce,msg));
        return true;
    };
    CHECK(pending.room.Broadcast(ab,deliver) == 2);
    CHECK((recipients == std::vector<U64>{B,C}));
    CHECK(pending.room.Broadcast({B,Token,Trip,A},deliver) == 0);
    CHECK(b.Read().count == 1 && c.Read().count == 1 && c.Read().pairs[0].to == B && c.Read().seq == 22);
    CHECK(b.Give(A) && b.Give(C) && c.Receive(B,Token,{B,Token,Trip,A}));
    CHECK(c.Read().count == 2 && c.Read().pairs[1].to == A);
    a.Drain(pending,false); CHECK(!pending.count);
    c.Drain(pending,true);
    CHECK(!c.Give(B) && !c.Receive(A,Token,{A,Token,Trip,C}) && c.Read().count == 2);
    c.Publish(23,Party(C,Trip+1),nullptr);
    CHECK(c.Read().seq == 23 && !c.Read().count && !c.Read().pairs[0].from);
    CHECK(!c.Receive(A,Token,ab) && !c.Read().count); // same sender, nonce, roster, different run
    CHECK(c.Receive(A,Token,{A,Token,Trip+1,B}) && c.Read().count == 1);

    // Six-player room: include people beyond the four visible cards, even if one cannot receive.
    const auto large = Party(A,Trip,6);
    recipients.clear();
    const auto sent = large.Broadcast(ab,[&](U64 peer,const auto&) { recipients.push_back(peer); return peer != B; });
    CHECK(sent == 4 && recipients.size() == 5 && recipients.back() == A+5);
    CHECK(!Party(A,Trip,1).Broadcast(ab,deliver));
    // Hold the missing result peers while their actors are gone. Release on return to the hub.
    auto held = Party(A);
    std::vector<U64> accepted;
    const auto accept = [&](U64 id) { accepted.push_back(id); };
    held.AcceptMissing([](U64 id) { return id == B; },accept);
    CHECK((accepted == std::vector<U64>{C}));
    accepted.clear();
    held.AcceptMissing([](U64) { return false; },accept);
    CHECK((accepted == std::vector<U64>{B,C}));
    held = {}; accepted.clear();
    held.AcceptMissing([](U64) { return false; },accept);
    CHECK(accepted.empty());
}

void Records() {
    RunTracker run;
    run.Begin(1000,1760000000); run.SetExpedition(Trip);
    FightRecord fight; fight.startMs = 1100; fight.endMs = 2500;
    for (U64 id : {A,B,C}) {
        auto& r = fight.rows.emplace_back(); r.id = id; r.inParty = true; r.local = id == A;
    }
    run.AddFight(fight,1760000001);
    const auto empty = records::Json(run.Current());
    CHECK(JsonObjectOk(empty) && empty.find(R"("kudos":[],"fights":)") != std::string::npos);
    // players[].mvp：没定过就不写；定了每人都写，至多一个 true；0 = 没有 MVP
    const auto crowns = [&](const std::string& json, const char* key) {
        unsigned n = 0; for (std::size_t at = 0; (at = json.find(key,at)) != std::string::npos; ++at) ++n; return n;
    };
    CHECK(!crowns(empty,R"("mvp")"));
    {
        RunTracker other = run;
        other.NoteMvp(B);
        const auto json = records::Json(other.Current());
        CHECK(JsonObjectOk(json) && crowns(json,R"("mvp":true)") == 1 && crowns(json,R"("mvp":false)") == 2);
        CHECK(json.find(R"("mvp":true)") > json.find(std::to_string(B)) && json.find(R"("mvp":true)") < json.find(std::to_string(C)));
        other.NoteMvp(0);
        const auto none = records::Json(other.Current());
        CHECK(JsonObjectOk(none) && !crowns(none,R"("mvp":true)") && crowns(none,R"("mvp":false)") == 3);
        other.End(3000,RunOutcome::Defeat);
        RunRecord done; CHECK(other.TakeFinished(done) && done.mvp == U64(0));
        other.Begin(9000,1760000009); CHECK(!other.Current().mvp);
    }
    std::vector<RunRecord> session;
    kudos::Sync sync; kudos::Batch batch;
    const auto seq = run.Current().serial;
    sync.Publish(seq,Party(A),&run.Current());
    CHECK(sync.Give(B) && sync.Receive(C,Token,{C,Token,Trip,B}));
    sync.Drain(batch,false);
    std::vector<U64> sent;
    auto send = [&](const kudos::Room& room, U64 to) { CHECK(room.self == A); sent.push_back(to); };
    CHECK(batch.Commit(run,session,send) == &run.Current() && sent.size() == 1 && sent[0] == B);
    run.End(3000,RunOutcome::Unknown);
    CHECK(run.TakeFinished(session.emplace_back()));
    auto& old = session.back();
    const auto file = records::FileName(old);
    const std::string prefix = R"("kudos":[{"from":"76561197960266001","to":"76561197960266002"},{"from":"76561197960266003","to":"76561197960266002"})";
    CHECK(records::Json(old).find(prefix + "]") != std::string::npos);
    // A click and a remote vote after RUN_FINISHED must patch the same record.
    sync.Publish(seq,Party(A),&old);
    CHECK(!sync.Give(B) && sync.Give(C) && sync.Receive(B,Token,{B,Token,Trip,A}));
    sync.Drain(batch,false);
    CHECK(batch.Commit(run,session,send) == &old && sent.size() == 2 && sent[1] == C);
    const auto all = prefix + R"(,{"from":"76561197960266001","to":"76561197960266003"},{"from":"76561197960266002","to":"76561197960266001"}])";
    auto& late = old.loadouts.emplace_back(); late.id = B; late.level = 15; late.source = LoadoutSource::Peer;
    const auto json = records::Json(old);
    CHECK(JsonObjectOk(json) && json.find(all) != std::string::npos && json.find(R"("level":15)") != std::string::npos);
    CHECK(records::FileName(old) == file && json.find(R"("id":"76561197960266001")") != std::string::npos);
    run.Begin(5000,1760000005); run.SetExpedition(Trip);
    CHECK(!batch.Commit(run,session,send) && run.Current().kudos.empty() && sent.size() == 2);
    run.NoteKudo({A,B}); run.NoteKudo({B,C});
    run.Adopt(old,5500,1760000006,false);
    CHECK(run.Current().serial == seq && run.Current().kudos.size() == 5);
    CHECK(records::Json(run.Current()).find(prefix) != std::string::npos);
    // Restart: history and resume sidecar, including old powers rows.
    ResumeNote note, decoded;
    note.serial = seq; note.wallStart = old.wallStart; note.expedition = Trip; note.lastWall = 1760000004;
    note.powers = {{0,R"({"v":1,"list":[{"id":8100000,"n":"test","r":1,"d":0,"t":431,"c":1}]})"}};
    const auto legacy = note.Encode();
    CHECK(ResumeNote::Decode(legacy,decoded) && decoded.kudos.empty() && decoded.powers == note.powers);
    note.kudos = old.kudos;
    CHECK(ResumeNote::Decode(note.Encode(),decoded) && decoded.kudos == old.kudos && decoded.powers == note.powers);
    const auto data = history::Save(session);
    std::vector<RunRecord> back;
    CHECK(history::Load(data.data(),data.size(),back) && back.size() == 1 && decoded.Matches(back.front()));
    if (back.empty()) return;
    back.front().kudos = decoded.kudos;
    RunTracker restart; restart.SeedSerial(seq); restart.Begin(500000,1760000020); restart.SetExpedition(Trip);
    sync.Publish(restart.Current().serial,{},&restart.Current());
    CHECK(!sync.Read().count);
    restart.Adopt(back.front(),500000,1760000020,true);
    sync.Publish(restart.Current().serial,Party(A),&restart.Current());
    sync.Drain(batch,false);
    CHECK(!batch.count && sync.Read().count == 4 && sync.Read().seq == seq && !sync.Give(B));
    CHECK(!sync.Receive(B,Token,{B,Token,Trip,A}));
    CHECK(records::FileName(restart.Current()) == file && records::Json(restart.Current()).find(all) != std::string::npos);
    CHECK(!ResumeNote::Decode(note.Encode()+"K 76561197960266001 76561197960266002\n",decoded));
    CHECK(!ResumeNote::Decode(legacy+"K 76561197960266001 0\n",decoded));
    CHECK(!ResumeNote::Decode(legacy+"K 76561197960266001 76561197960266002junk\n",decoded));
}
}
int main() {
    Protocol(); RoomAndLifetime(); Records();
    std::printf("RESULT KudosTests pass=%u fail=%u\n",checks-failures,failures);
    return failures ? 1 : 0;
}
